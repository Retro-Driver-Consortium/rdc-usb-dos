/* Portable COMM dispatch against the UART register model and a fake host.
   Written new in rdc-usb-dos (design record 0016, step 7e). */
#ifndef __NT__
#define _DEFAULT_SOURCE
#endif
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <setjmp.h>
#include <signal.h>
#ifdef __NT__
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#undef ERROR
#else
#include <sys/mman.h>
#include <unistd.h>
#endif
#include "rdcucomd.h"
#include "rdcucomq.c"
#include "rdcucomu.c"
#include "rdcucomd.c"
#include "comuart.h"

#define IE(name) RDCU_CQ_IE_##name
#define ERROR(name) RDCU_CQ_CE_##name
#define INVALID RDCU_COMD_INVALID
#define BASEIRQ(base, irq) (((unsigned long)(irq) << 16) | (base))

static struct {
    struct uart uart[RDCU_COMD_UARTS];
    unsigned bios[RDCU_COMD_UARTS];
    int base[RDCU_COMD_UARTS], irq[RDCU_COMD_UARTS], fifo[RDCU_COMD_UARTS];
    unsigned base_reads, irq_reads, fifo_reads;
    unsigned char pic[2], irr[2], original[16];
    unsigned deliveries[16], idle_deliveries[16];
    unsigned line_checks, refused_line, stalled_irq, edge_peer;
    unsigned users[16], installs[16], restores[16], vector[16];
    unsigned old_vector[16], watch_probe, probe_pending;
    unsigned probe_target, probe_masks[2], probe_windows;
    unsigned flags, enters, leaves, violations, io;
    unsigned last_dos, denied, reject_install, reject_remove, usb;
    unsigned clock_step, auto_tx, tx_completes_in_window;
    unsigned fail_open, close_rx, xoff_seen, xon_seen;
    unsigned tx_at_fall[RDCU_COMD_UARTS];
    unsigned out2_rises[RDCU_COMD_UARTS], mcr_at_out2_rise[RDCU_COMD_UARTS];
    unsigned long handoff_at[RDCU_COMD_UARTS];
    unsigned long edge_at[16], irq_delay[16], tx_ready;
    unsigned block_mode, block_progress, block_max, block_peer;
    unsigned block_parity, block_notify, replace_irq;
    unsigned long now, wait_time;
    unsigned freeze_system_time;
    unsigned detaches;
    unsigned notices, id, window, cause;
    unsigned quiet_hooks;
    unsigned task_probe, task_ticks, task_post_fail, notice_fail;
} hw;
static struct rdcu_comd d;
static struct rdcu_comd_host host;
static struct rdcu_cq_dcb dcb;
static char rx[RDCU_COMD_UARTS][8], tx[RDCU_COMD_UARTS][8];
static unsigned checks, failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("comdmodel: FAIL %s\n", what);
    }
}

static void task_timer(void);

static unsigned enter_host(void *ctx)
{
    unsigned flags = hw.flags;

    (void)ctx;
    if (flags && hw.task_probe == 1) {
        hw.task_probe = 2;
        task_timer(); /* immediately before taking the queue lock */
        hw.task_probe = 3;
    }
    hw.enters++;
    hw.flags = 0;
    return flags;
}

/* A simulated PIC delivery uses the installed slot, including its peer.
   A request can be latched even though neither UART has an IIR source. */
static void deliver(unsigned line)
{
    unsigned i, claimed = 0;
    unsigned char bit = (unsigned char)(1u << (line % 8));

    if (!(hw.irr[line / 8] & bit) || (hw.pic[line / 8] & bit) ||
        line == hw.stalled_irq || hw.now - hw.edge_at[line] < hw.irq_delay[line])
        return;
    hw.irr[line / 8] &= (unsigned char)~bit;
    if (hw.probe_pending && line == hw.watch_probe) {
        hw.probe_target = hw.vector[line];
        hw.probe_pending = 0;
    }
    if (!hw.users[line]) {
        hw.violations += hw.vector[line] != 0x4321;
        return;
    }
    hw.flags = 0;
    for (i = 0; i < RDCU_COMD_UARTS; i++)
        if (hw.users[line] & (1u << i))
            claimed |= rdcu_comd_service(&d, &d.uart[i].ur);
    hw.flags = 0x200;
    hw.deliveries[line]++;
    if (!claimed)
        hw.idle_deliveries[line]++;
}

static void pend_rx(unsigned id, unsigned char byte)
{
    struct uart *u = &hw.uart[id];
    unsigned line = d.uart[id].ur.irq;

    u->rx_head = 0;
    u->rx_count = 1;
    u->timeout = 1;
    u->rx[0] = byte;
    u->errors[0] = 0;
    hw.irr[line / 8] |= (unsigned char)(1u << (line % 8));
}

static void leave_host(void *ctx, unsigned flags)
{
    unsigned i;

    (void)ctx;
    hw.violations += hw.flags != 0;
    hw.leaves++;
    hw.flags = flags;
    if (flags && hw.task_probe == 5 && !d.usb.busy) {
        hw.task_probe = 6;
        task_timer(); /* after the reservation has been released */
    }
    if (flags && hw.task_probe == 3 && d.usb.busy) {
        hw.task_probe = 4;
        task_timer(); /* queue lock released, transfer reserved */
    }
    if (flags) {
        if (hw.replace_irq) {
            hw.replace_irq = 0;
            pend_rx(0, 'Q');
            deliver(4);
        }
        if (hw.probe_pending && hw.probe_windows < 2)
            hw.probe_masks[hw.probe_windows++] = hw.pic[hw.watch_probe / 8];
        hw.wait_time += hw.clock_step;
        if (!hw.freeze_system_time)
            hw.now += hw.clock_step;
        if (hw.close_rx) {
            static const unsigned char incoming[] = {0x13, 'r', 's', 0x11};
            unsigned phase = hw.close_rx - 1;

            pend_rx(0, incoming[phase]);
            deliver(4);
            if (phase == 0)
                hw.xoff_seen = d.uart[0].cq.xoff_held;
            if (phase == 3) {
                hw.xon_seen = !d.uart[0].cq.xoff_held;
                hw.close_rx = 0;
            } else {
                hw.close_rx++;
            }
        }
        if (hw.block_mode) {
            unsigned progress = hw.block_mode == 1 ? d.uart[0].cq.txcount :
                                65 - d.uart[0].cq.rxcount;
            unsigned moved = progress - hw.block_progress;

            if (moved > hw.block_max)
                hw.block_max = moved;
            if (moved && progress < 65) {
                pend_rx(1, (unsigned char)progress);
                deliver(3);
                hw.block_peer++;
            }
            hw.block_progress = progress;
        }
        if ((hw.block_notify == RDCU_CQ_CN_TRANSMIT && d.uart[0].cq.txcount == 16) ||
            (hw.block_notify == RDCU_CQ_CN_RECEIVE && d.uart[0].cq.rxcount == 16)) {
            hw.block_notify = 0;
            /* A receive IRQ also enables THRE for newly queued output. */
            pend_rx(0, 'N');
        }
        if (hw.block_parity && d.uart[0].cq.rxcount == 16) {
            hw.block_parity = 0;
            pend_rx(0, 'P');
            hw.uart[0].errors[0] = UR_LSR_PARITY;
        }
        for (i = 1; i < 16; i++)
            deliver(i);
        if (hw.auto_tx && hw.now >= hw.tx_ready) {
            for (i = 0; i < RDCU_COMD_UARTS; i++) {
                hw.uart[i].shift_busy = hw.uart[i].tx_holding != 0 &&
                                        !hw.tx_completes_in_window;
                hw.uart[i].tx_holding = 0;
            }
        }
    }
}

static unsigned long bios_now_host(void *ctx)
{
    (void)ctx;
    return hw.freeze_system_time ? hw.wait_time : hw.now;
}

static unsigned bios_host(void *ctx, unsigned id)
{
    (void)ctx;
    return hw.bios[id];
}

static int setting_host(void *ctx, const char *name, unsigned *value)
{
    unsigned id = (unsigned)(name[3] - '1');
    int setting = -1;

    (void)ctx;
    if (!hw.flags || strncmp(name, "COM", 3) || id >= RDCU_COMD_UARTS) {
        hw.violations++;
        return 0;
    }
    if (!strcmp(name + 4, "Base")) {
        hw.base_reads++;
        setting = hw.base[id];
    } else if (!strcmp(name + 4, "Irq")) {
        hw.irq_reads++;
        setting = hw.irq[id];
    } else if (!strcmp(name + 4, "FIFO")) {
        hw.fifo_reads++;
        setting = hw.fifo[id];
    } else {
        hw.violations++;
    }
    if (setting < 0)
        return 0;
    *value = (unsigned)setting;
    return 1;
}

static int usb_host(void *ctx, unsigned id)
{
    (void)ctx;
    return id == hw.usb;
}

static int available_host(void *ctx, unsigned id, unsigned base)
{
    (void)ctx;
    (void)base;
    return id != hw.denied;
}

static int line_host(void *ctx, unsigned irq)
{
    (void)ctx;
    hw.violations += !hw.flags;
    hw.line_checks++;
    return irq != hw.refused_line;
}

static unsigned port_slot(unsigned port)
{
    unsigned i;

    for (i = 0; i < RDCU_COMD_UARTS; i++)
        if (port >= hw.uart[i].base && port - hw.uart[i].base < 8)
            break;
    return i;
}

static unsigned char in_host(void *ctx, unsigned port)
{
    unsigned i;

    (void)ctx;
    hw.violations += hw.flags != 0;
    hw.io++;
    if (port == 0x21 || port == 0xA1)
        return hw.pic[port == 0xA1];
    if (port == 0x20 || port == 0xA0)
        return hw.irr[port == 0xA0];
    i = port_slot(port);
    if (i == RDCU_COMD_UARTS)
        return 0xFF;
    /* All probe traffic to the scratch register must be PIC-masked. */
    if (port == hw.uart[i].base + 7 && !d.uart[i].ur.opened) {
        unsigned irq = d.uart[i].ur.irq;
        hw.violations += irq > 15 || !(hw.pic[irq / 8] & (1u << (irq % 8)));
    }
    return inb_model(&hw.uart[i], port);
}

static void out_host(void *ctx, unsigned port, unsigned char byte)
{
    unsigned i;

    (void)ctx;
    hw.violations += hw.flags != 0;
    hw.io++;
    if (port == 0x21 || port == 0xA1) {
        hw.pic[port == 0xA1] = byte;
        return;
    }
    i = port_slot(port);
    if (port == 0x20 || port == 0xA0) {
        hw.violations += byte != 0x0A;
        return;
    }
    if (i < RDCU_COMD_UARTS) {
        unsigned falls = hw.uart[i].out2_falls;
        unsigned line = d.uart[i].ur.irq;

        if (port == hw.uart[i].base + UR_MCR &&
            !(hw.uart[i].mcr & UR_MCR_OUT2) &&
            (byte & UR_MCR_OUT2)) {
            hw.out2_rises[i]++;
            hw.mcr_at_out2_rise[i] = byte;
        }
        hw.uart[i].pic_masked = line < 16 && (hw.pic[line / 8] & (1u << (line % 8)));
        outb_model(&hw.uart[i], port, byte);
        if (hw.uart[i].out2_falls != falls) {
            hw.tx_at_fall[i] = hw.uart[i].tx_holding + hw.uart[i].shift_busy;
            hw.handoff_at[i] = hw.now;
            hw.edge_at[line] = hw.now;
            if (line == hw.watch_probe && !d.uart[i].open)
                hw.probe_pending = 1;
            hw.irr[line / 8] |= (unsigned char)(1u << (line % 8));
            if (hw.edge_peer < RDCU_COMD_UARTS && hw.edge_peer != i) {
                pend_rx(hw.edge_peer, 'S');
                hw.edge_peer = 0xFF;
            }
        }
    }
}

static int vector_host(void *ctx, int install, int through_dos,
                       struct rdcu_ur *ur, unsigned probe_mask)
{
    unsigned i = port_slot(ur->base), irq = ur->irq;
    unsigned char *pic, bit;
    unsigned slot = 1u << i;

    (void)ctx;
    hw.violations += hw.flags == 0;
    if (!irq || irq > 15 || i == RDCU_COMD_UARTS) {
        hw.violations++;
        return 0;
    }
    pic = &hw.pic[irq / 8];
    bit = (unsigned char)(1u << (irq % 8));
    hw.violations += hw.uart[i].ier != 0;
    hw.quiet_hooks++;
    hw.last_dos = through_dos != 0;
    if (install) {
        if (i == hw.reject_install || (hw.users[irq] & slot) ||
            (hw.users[irq] && (irq != 3 && irq != 4)))
            return 0;
        if (!hw.users[irq]) {
            int held = (probe_mask & RDCU_COMD_PROBE_HELD) != 0;

            hw.original[irq] = (unsigned char)((held ? probe_mask : *pic) & bit);
            if (!held)
                *pic &= (unsigned char)~bit;
            hw.old_vector[irq] = hw.vector[irq];
            hw.vector[irq] = 0x1111;
            hw.installs[irq]++;
        }
        hw.users[irq] |= slot;
        if (hw.fail_open)
            ur->type = RDCU_UR_NONE;
    } else {
        hw.violations += (hw.irr[irq / 8] & bit) != 0;
        if (i == hw.reject_remove || !(hw.users[irq] & slot))
            return 0;
        hw.users[irq] &= ~slot;
        if (!hw.users[irq]) {
            *pic = (unsigned char)((*pic & ~bit) | hw.original[irq]);
            hw.vector[irq] = hw.old_vector[irq];
            hw.restores[irq]++;
        }
    }
    return 1;
}

static void detach_host(void *ctx)
{
    unsigned irq, i;

    (void)ctx;
    hw.violations += hw.flags == 0;
    hw.detaches++;
    for (irq = 1; irq < 16; irq++) {
        unsigned char bit = (unsigned char)(1u << (irq % 8));

        if (!hw.users[irq])
            continue;
        for (i = 0; i < RDCU_COMD_UARTS; i++)
            if (hw.users[irq] & (1u << i))
                hw.violations += hw.uart[i].ier != 0;
        hw.pic[irq / 8] = (unsigned char)((hw.pic[irq / 8] & ~bit) | hw.original[irq]);
        hw.vector[irq] = hw.old_vector[irq];
        hw.restores[irq]++;
        hw.users[irq] = 0;
    }
}

static int notify_host(void *ctx, unsigned id, unsigned window, unsigned cause)
{
    (void)ctx;
    hw.violations += hw.flags == 0;
    hw.notices++;
    hw.id = id;
    hw.window = window;
    hw.cause = cause;
    return !hw.notice_fail;
}

static void fresh(unsigned mode)
{
    static const unsigned bios[] = {0x3F8, 0x2F8, 0x3E8, 0x2E8};
    unsigned i;

    memset(&hw, 0, sizeof(hw));
    memset(&host, 0, sizeof(host));
    memset(&dcb, 0, sizeof(dcb));
    hw.flags = 0x200;
    hw.clock_step = 1;
    hw.pic[0] = 0xFF;
    hw.pic[1] = 0xFF;
    hw.denied = hw.reject_install = hw.reject_remove = 0xFF;
    hw.edge_peer = hw.stalled_irq = hw.refused_line = 0xFF;
    hw.usb = 5;
    for (i = 0; i < RDCU_COMD_UARTS; i++) {
        hw.uart[i].base = hw.bios[i] = bios[i];
        hw.uart[i].type = RDCU_UR_16550A;
        hw.uart[i].lcr = 0x83;
        hw.uart[i].divisor = 24;
        hw.uart[i].msr = 0xB0;
        hw.uart[i].mcr = UR_MCR_RTS;
        hw.base[i] = hw.irq[i] = hw.fifo[i] = -1;
    }
    for (i = 1; i < 16; i++)
        hw.vector[i] = 0x4321;
    hw.probe_target = 0xFFFF;
    host.io.inb = in_host;
    host.io.outb = out_host;
    host.mode = mode;
    host.win31 = 1;
    host.now = bios_now_host;
    host.setting = setting_host;
    host.bios_base = bios_host;
    host.usb_id = usb_host;
    host.uart_available = available_host;
    host.vector = vector_host;
    host.detach_uarts = detach_host;
    host.enter = enter_host;
    host.leave = leave_host;
    host.notify = notify_host;
    dcb.BaudRate = 9600;
    dcb.ByteSize = 8;
    dcb.fBinary = 1;
    dcb.fParity = 1;
    dcb.Parity = 1;
    dcb.XonChar = 0x11;
    dcb.XoffChar = 0x13;
    rdcu_comd_init(&d, &host);
}

static void locked(void)
{
    check(hw.flags == 0x200 && hw.enters == hw.leaves && !hw.violations,
          "exclusion balanced, PIC probe masked, vectors and notification in task context");
}

static int queues(unsigned id, unsigned size)
{
    struct rdcu_comd_queues q;

    q.rx = rx[id];
    q.tx = tx[id];
    q.rxsize = q.txsize = (unsigned short)size;
    return rdcu_comd_setque(&d, id, &q);
}

static void open_port(unsigned id)
{
    check(queues(id, 8) == 0, "setque before open");
    check(rdcu_comd_inicom(&d, id, &dcb) == 0, "inicom opens UART");
}

static void irq(unsigned id)
{
    unsigned flags = enter_host(0);

    check(rdcu_comd_service(&d, &d.uart[id].ur) == 1, "service finds active UART");
    leave_host(0, flags);
}

static void receive(unsigned id, unsigned char byte, unsigned error)
{
    struct uart *u = &hw.uart[id];

    u->rx_head = 0;
    u->rx_count = 1;
    u->timeout = 1;
    u->rx[0] = byte;
    u->errors[0] = (unsigned char)error;
    irq(id);
}

static void bad_ids(void)
{
    struct rdcu_cq_comstat s;
    char byte;

    fresh(RDCU_COMD_REAL);
    check(rdcu_comd_inicom(&d, 4, &dcb) == IE(BADID), "unassigned serial id");
    check(rdcu_comd_inicom(&d, 0x83, &dcb) == IE(BADID), "invalid LPT id");
    check(rdcu_comd_inicom(&d, 0x100, &dcb) == IE(BADID), "invalid wide id");
    check(rdcu_comd_inicom(&d, 5, &dcb) == IE(HARDWARE), "USB has no device");
    check(rdcu_comd_inicom(&d, 0x80, &dcb) == IE(HARDWARE), "LPT has no device");
    check(rdcu_comd_setcom(&d, 0x83, &dcb) == IE(BADID), "setcom bad id");
    check(rdcu_comd_setcom(&d, 0, &dcb) == IE(NOPEN), "setcom before open");
    check(rdcu_comd_setque(&d, 0x83, 0) == (int)INVALID, "setque bad id");
    check(rdcu_comd_setque(&d, 0x80, 0) == IE(HARDWARE), "setque no printer");
    check(rdcu_comd_reccom(&d, 5) == -1, "reccom absent USB");
    check(rdcu_comd_sndcom(&d, 5, 'A') == (int)INVALID, "sndcom absent USB");
    check(rdcu_comd_ctx(&d, 0x80, 'A') == (int)INVALID, "ctx absent printer");
    check(rdcu_comd_trmcom(&d, 5) == (int)INVALID, "trmcom absent USB");
    check(rdcu_comd_stacom(&d, 0x80, &s) == INVALID, "stacom absent printer");
    check(rdcu_comd_cextfcn(&d, 0x83, RDCU_COMD_GETMAXCOM) == INVALID &&
          rdcu_comd_cextfcn(&d, 0x7F, 0) == INVALID,
          "Windows 3.1 escapes on an invalid byte ID answer GetDEB's 8000h");
    d.host.win31 = 0;
    check(rdcu_comd_cextfcn(&d, 0x83, RDCU_COMD_GETMAXCOM) == INVALID,
          "Windows 3.0 escapes on an invalid ID answer GetDEB's 8000h");
    d.host.win31 = 1;
    check(rdcu_comd_cextfcn(&d, 0x80, RDCU_COMD_RESETDEV) == INVALID,
          "reset absent printer");
    check(rdcu_comd_cextfcn(&d, 5, RDCU_COMD_GETBASEIRQ) == 0, "USB base and IRQ zero");
    check(rdcu_comd_cflush(&d, 0x80, 0) == (int)INVALID, "flush absent printer");
    check(!rdcu_comd_cevt(&d, 5, 0xFFFF), "cevt absent USB");
    check(!rdcu_comd_cevtget(&d, 5, 0xFFFF), "cevtget absent USB");
    check(rdcu_comd_csetbrk(&d, 5) == (int)INVALID, "break absent USB");
    check(rdcu_comd_cclrbrk(&d, 5) == (int)INVALID, "clear break absent USB");
    check(!rdcu_comd_getdcb(&d, 0x80), "getdcb absent printer");
    check(!rdcu_comd_write(&d, 5, "A", 1), "write absent USB");
    check(!rdcu_comd_read(&d, 5, &byte, 1), "read absent USB");
    check(!rdcu_comd_enable(&d, 0x80, 1, 1, 1), "notify absent printer");
    check(rdcu_comd_suspend(&d) && rdcu_comd_reactivate(&d), "real no-op switch");
    rdcu_comd_tick(&d);
    check(!hw.io && !hw.quiet_hooks, "non-UART dispatch never touches hardware");
    hw.usb = 0;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) && !hw.io,
          "USB ownership overrides a numbered UART");
    locked();
}

/* GetDEB finds COM1 to COM4 open or not: a port never opened answers
   as a closed one, from its record and without hardware access. */
static void never_opened_ids(void)
{
    unsigned win31;

    for (win31 = 0; win31 <= 1; win31++) {
        fresh(RDCU_COMD_REAL);
        d.host.win31 = (unsigned char)win31;
        check(rdcu_comd_cevt(&d, 1, 0xFFFF) == &d.uart[1].events &&
              !d.uart[1].events.word && !rdcu_comd_cevtget(&d, 1, 0xFFFF),
              "a never-opened COM2 gives its resident event block");
        check(!rdcu_comd_cflush(&d, 1, 0) && !rdcu_comd_cflush(&d, 1, 1) &&
              !rdcu_comd_csetbrk(&d, 1) && !rdcu_comd_cclrbrk(&d, 1) &&
              !rdcu_comd_cextfcn(&d, 1, RDCU_CQ_SETXON) &&
              !rdcu_comd_cextfcn(&d, 1, RDCU_COMD_RESETDEV) &&
              !rdcu_comd_cextfcn(&d, 1, 0x7FFF) && !rdcu_comd_stacom(&d, 1, 0),
              "a never-opened COM2 answers its error word");
        check(rdcu_comd_cextfcn(&d, 1, RDCU_COMD_GETMAXCOM) ==
              (win31 ? RDCU_COMD_UARTS - 1 : 0),
              "a never-opened COM2 serves GETMAXCOM on Windows 3.1 only");
        check(rdcu_comd_ctx(&d, 1, 'A') == 0 && rdcu_comd_ctx(&d, 1, 'B') == 0x4000 &&
              d.uart[1].cq.tximc == 'A', "a never-opened COM2 keeps one immediate byte");
        check(rdcu_comd_enable(&d, 1, 0, 0, 0) == 1 && !d.uart[1].window,
              "a never-opened COM2 answers notification with 1");
        check(!rdcu_comd_cevt(&d, 4, 0) && rdcu_comd_cflush(&d, 4, 0) == (int)INVALID &&
              rdcu_comd_ctx(&d, 4, 'A') == (int)INVALID,
              "COM5 has no stock record and stays invalid");
        check(!hw.io, "never-opened answers touch no UART");
        open_port(1);
        check(!d.uart[1].cq.txim && rdcu_comd_trmcom(&d, 1) == 0,
              "opening discards the immediate byte queued while never opened");
        locked();
    }
}

static void discovery(void)
{
    unsigned seen;
    int query = RDCU_COMD_GETBASEIRQ;

    fresh(RDCU_COMD_REAL);
    check(rdcu_comd_cextfcn(&d, 0, RDCU_COMD_GETMAXLPT) == 0x82, "max LPT id");
    check(rdcu_comd_cextfcn(&d, 0, RDCU_COMD_GETMAXCOM) == 3, "max COM id");
    hw.base[2] = 0x2E0;
    hw.base[3] = 0x3E0;
    check(rdcu_comd_cextfcn(&d, 2, query) == BASEIRQ(0x3E8, 4), "COM3 BIOS wins");
    check(rdcu_comd_cextfcn(&d, 3, query) == BASEIRQ(0x2E8, 3), "COM4 BIOS wins");
    check(!hw.base_reads, "BIOS base skips INI");
    hw.bios[2] = hw.bios[3] = 0;
    check(rdcu_comd_cextfcn(&d, 2, query) == BASEIRQ(0x2E0, 4), "COM3 INI next");
    check(rdcu_comd_cextfcn(&d, 3, query) == BASEIRQ(0x3E0, 3), "COM4 INI next");
    hw.base[2] = hw.base[3] = -1;
    check(rdcu_comd_cextfcn(&d, 2, query) == BASEIRQ(0x3E8, 4), "COM3 fallback");
    check(rdcu_comd_cextfcn(&d, 3, query) == 0xFFFFFFFFUL, "COM4 no fallback");
    d.host.ps2 = 1;
    check(rdcu_comd_cextfcn(&d, 2, query) == BASEIRQ(0x3E8, 3), "PS/2 COM3 default");
    hw.bios[0] = 0x2F8;
    check(rdcu_comd_cextfcn(&d, 0, query) == BASEIRQ(0x2F8, 3), "COM1 swapped default");
    check(rdcu_comd_cextfcn(&d, 1, query) == BASEIRQ(0x2F8, 3), "COM2 default");
    hw.irq[2] = 15;
    check(rdcu_comd_cextfcn(&d, 2, query) == BASEIRQ(0x3E8, 15), "INI IRQ first");
    check(rdcu_comd_cextfcn(&d, 2, 11) == BASEIRQ(0x3E8, 15), "GETBASEIRQ alias");
    check(queues(2, 8) == 0, "COM3 queues");
    hw.irq[2] = 0;
    check(rdcu_comd_inicom(&d, 2, &dcb) == IE(HARDWARE), "IRQ zero refused");
    hw.irq[2] = 16;
    check(rdcu_comd_inicom(&d, 2, &dcb) == IE(HARDWARE), "IRQ 16 refused");
    check(!hw.io, "invalid IRQ does no I/O");
    hw.irq[2] = 15;
    check(rdcu_comd_inicom(&d, 2, &dcb) == 0 && hw.users[15] == 4,
          "IRQ 15 hooks the slave line");
    check(rdcu_comd_trmcom(&d, 2) == 0 && hw.pic[1] == 0xFF,
          "IRQ 15 restores slave mask");
    locked();

    fresh(RDCU_COMD_REAL);
    check(rdcu_comd_setque(&d, 0, 0) == IE(MEMORY), "null queues refused");
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(MEMORY), "open needs queues");
    check(queues(0, 8) == 0, "install valid queues");
    check(rdcu_comd_inicom(&d, 0, 0) == IE(DEFAULT), "null DCB refused");
    dcb.ByteSize = 4;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(BYTESIZE), "bad byte size");
    dcb.ByteSize = 8;
    dcb.BaudRate = 0;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(BAUDRATE), "bad baud rate");
    dcb.BaudRate = 9600;
    dcb.Parity = 5;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(DEFAULT), "bad parity");
    dcb.Parity = 0;
    dcb.ByteSize = 5;
    dcb.StopBits = 2;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(DEFAULT), "impossible UART stop bits");
    dcb.ByteSize = 8;
    dcb.StopBits = 0;
    check(!hw.users[4] && !hw.installs[4] && !d.uart[0].open,
          "bad DCB never installs a vector");
    seen = hw.io;
    hw.denied = 0;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) && hw.io == seen,
          "serial mouse ownership blocks all I/O");
    hw.denied = 0xFF;
    hw.uart[0].mcr |= UR_MCR_OUT2;
    hw.uart[0].ier = UR_IER_BASE;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
          !hw.uart[0].out2_falls && hw.uart[0].ier == UR_IER_BASE && !hw.installs[4],
          "OUT2 with IER enabled prevents probing and vector installation");
    hw.uart[0].mcr &= ~UR_MCR_OUT2;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) && hw.uart[0].ier == UR_IER_BASE,
          "active IER is left alone");
    hw.uart[0].ier = 0;
    hw.uart[0].bad_ier = 1;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) && hw.pic[0] == 0xFF,
          "failed probe restores PIC");
    hw.uart[0].bad_ier = 0;
    hw.reject_install = 0;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) && !hw.uart[0].ier,
          "failed vector leaves UART quiet");
    hw.reject_install = 0xFF;
    hw.fifo[0] = 0;
    hw.uart[0].mcr = UR_MCR_OUT2 | 0x04;  /* OUT1 */
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0 && !hw.uart[0].fifo && !hw.last_dos,
          "OUT2 with IER disabled opens using the real path and COM1FIFO=0");
    check(hw.uart[0].out2_falls == 1 && hw.uart[0].masked_irq_edges == 1 &&
          hw.out2_rises[0] == 1 && hw.mcr_at_out2_rise[0] == (UR_MCR_OUT2 | 0x04) &&
          d.uart[0].ur.saved_mcr == (UR_MCR_OUT2 | 0x04),
          "idle probe gates OUT2 while masked and restores the original MCR");
    check(rdcu_comd_inicom(&d, 0, 0) == IE(OPEN), "double open wins over DCB error");
    hw.bios[1] = hw.bios[0];
    check(queues(1, 8) == 0 && rdcu_comd_inicom(&d, 1, &dcb) == IE(HARDWARE),
          "a second ID cannot own the same register window");
    check(rdcu_comd_trmcom(&d, 0) == 0 && !(hw.uart[0].mcr & 3),
          "close drops handshake lines");
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(MEMORY), "close clears USER queues");
    d.host.win31 = 0;
    seen = hw.fifo_reads;
    open_port(0);
    check(hw.uart[0].fifo && hw.fifo_reads == seen, "old Windows has no FIFO key");
    check(rdcu_comd_trmcom(&d, 0) == 0, "real close");
    locked();
}

static void open_ownership(void)
{
    unsigned falls;

    fresh(RDCU_COMD_REAL);
    hw.pic[0] &= (unsigned char)~(1u << 4);
    hw.vector[4] = 0x4321;
    d.host.line_ok = line_host;
    hw.refused_line = 4;
    hw.uart[0].mcr |= UR_MCR_OUT2;
    hw.uart[0].ier = 0;
    check(queues(0, 8) == 0, "prepare queues for line check");
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
          hw.line_checks == 1 && !hw.users[4] && !hw.quiet_hooks,
          "host refusal leaves unmasked IRQ uninstalled");
    check(!hw.uart[0].out2_falls, "host refusal precedes the probe's OUT2 edge");
    hw.refused_line = 0xFF;
    hw.watch_probe = 4;
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0 && hw.line_checks == 2 && hw.users[4] == 1,
          "host accepts unmasked IRQ");
    check(hw.uart[0].out2_falls == 1 && hw.uart[0].masked_irq_edges == 1 &&
          !hw.original[4] && !(hw.irr[0] & (1u << 4)),
          "accepted master probe saves the entry mask and drains its request");
    check(hw.probe_windows == 2 && hw.probe_masks[0] == 0xFF,
          "probe IRQ is still masked at IF restore before vector install");
    check(hw.probe_masks[1] == 0xEF && hw.probe_target == 0x1111 &&
          hw.idle_deliveries[4] == 1,
          "first IF restore after install delivers the idle request to the installed vector");
    hw.watch_probe = 0;
    open_port(2);
    check(hw.line_checks == 2, "shared slot keeps first-install line decision");
    check(rdcu_comd_trmcom(&d, 0) == 0 && rdcu_comd_trmcom(&d, 2) == 0,
          "close accepted shared line");
    locked();

    fresh(RDCU_COMD_REAL);
    hw.irq[0] = 10;
    hw.pic[1] &= (unsigned char)~(1u << 2);
    hw.vector[10] = 0;  /* No previous handler on this unmasked line. */
    d.host.line_ok = line_host;
    hw.refused_line = 10;
    hw.uart[0].mcr |= UR_MCR_OUT2;
    check(queues(0, 8) == 0, "prepare COM1 queues for slave IRQ check");
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
          hw.line_checks == 1 && !hw.users[10],
          "host refusal leaves unmasked slave IRQ uninstalled");
    check(!hw.uart[0].out2_falls, "host refusal on IRQ 10 precedes the probe's OUT2 edge");
    hw.refused_line = 0xFF;
    hw.watch_probe = 10;
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0 && hw.line_checks == 2 && hw.users[10] == 1,
          "host accepts unmasked slave IRQ");
    check(hw.uart[0].out2_falls == 1 && hw.uart[0].masked_irq_edges == 1 &&
          !hw.original[10] && !(hw.irr[1] & (1u << 2)) &&
          hw.pic[0] == 0xFF && hw.pic[1] == 0xFB,
          "accepted slave probe saves the entry mask and drains its request");
    check(hw.probe_windows == 2 && hw.probe_masks[0] == 0xFF &&
          hw.probe_masks[1] == 0xFB && hw.probe_target == 0x1111 &&
          hw.idle_deliveries[10] == 1,
          "idle slave probe edge reaches RDC with no prior handler");
    hw.watch_probe = 0;
    check(rdcu_comd_trmcom(&d, 0) == 0 && !hw.vector[10] && hw.pic[1] == 0xFB,
          "close restores the absent slave vector and its unmasked bit");

    hw.uart[0].mcr &= (unsigned char)~UR_MCR_OUT2;
    hw.reject_install = 0;
    check(queues(0, 8) == 0 && rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
          !hw.users[10] && hw.pic[1] == 0xFB && hw.line_checks == 3,
          "vector rejection restores the originally unmasked slave line");
    hw.reject_install = 0xFF;

    hw.pic[1] |= 1u << 2;
    hw.uart[0].mcr |= UR_MCR_OUT2;
    hw.refused_line = 10;
    falls = hw.uart[0].out2_falls;
    check(queues(0, 8) == 0, "prepare COM1 queues for masked slave IRQ check");
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
          hw.line_checks == 4 && !hw.users[10] && hw.uart[0].out2_falls == falls + 1,
          "host refusal on masked IRQ 10 follows the probe's OUT2 edge");
    locked();

    fresh(RDCU_COMD_REAL);
    check(queues(0, 8) == 0, "prepare queues for failed-open rollback");
    hw.fail_open = 1;
    hw.reject_remove = 0;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) && hw.users[4] == 1 &&
          d.uart[0].hooked && !d.uart[0].open && !hw.uart[0].ier,
          "rejected open rollback retains a quiet hook");
    hw.fail_open = 0;
    hw.reject_remove = 0xFF;
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0 && hw.installs[4] == 2 &&
          hw.restores[4] == 1, "retry removes stranded slot before opening");
    check(rdcu_comd_trmcom(&d, 0) == 0, "close after open retry");
    locked();
}

static void exports(void)
{
    struct uart *u = &hw.uart[0];
    struct rdcu_comd_events *events;
    struct rdcu_cq_comstat status;
    struct rdcu_cq_dcb *saved, *resident;
    char readback[4];
    unsigned f, accesses;

    fresh(RDCU_COMD_REAL);
    resident = rdcu_comd_getdcb(&d, 0);
    check(resident && resident->Id == 0 &&
          rdcu_comd_getdcb(&d, 3) && rdcu_comd_getdcb(&d, 3)->Id == 3,
          "getdcb exposes valid closed UARTs before open");
    open_port(0);
    check(rdcu_comd_reccom(&d, 0) == -2, "empty reccom");
    check(rdcu_comd_enable(&d, 0, 0x4142, 1, 0) == 1, "enable notification");
    events = rdcu_comd_cevt(&d, 0, 0xFFFF);
    check(events && events->modem == 0xB0 &&
          (unsigned char *)&events->modem - (unsigned char *)&events->word == 35,
          "live event word with modem at offset 35");
    if (!events)
        return;
    receive(0, 0xFE, 0);
    check(!hw.notices && (events->word & RDCU_CQ_EV_RXCHAR),
          "ISR updates event address and only flags notification");
    rdcu_comd_tick(&d);
    check(!hw.notices, "timer keeps pending notification out of interrupt context");
    check(!rdcu_comd_stacom(&d, 0, 0) &&
          hw.notices == 1 && hw.id == 0 && hw.window == 0x4142 &&
          hw.cause == (RDCU_CQ_CN_RECEIVE | RDCU_CQ_CN_EVENT),
          "task dispatch posts due causes");
    check(!rdcu_comd_stacom(&d, 0, 0) && hw.notices == 1,
          "notification is one shot until rearmed");
    u->msr = 0xC0;
    u->modem_irq = 3;
    irq(0);
    check(events->modem == 0xC3 && (events->word & RDCU_CQ_EV_CTS),
          "ISR copies full MSR including RI and deltas");
    f = events->word;
    check(rdcu_comd_cevtget(&d, 0, RDCU_CQ_EV_CTS) == f &&
          events->word == (f & ~RDCU_CQ_EV_CTS), "cevtget returns full word before clearing");
    check(rdcu_comd_reccom(&d, 0) == 0xFE && hw.notices == 2,
          "reccom returns byte and posts from task context");
    receive(0, 'R', 0);
    check(!rdcu_comd_stacom(&d, 0, 0) && hw.notices == 3 &&
          hw.cause == RDCU_CQ_CN_RECEIVE,
          "a rearmed receive trigger posts exactly one new message");
    check(!rdcu_comd_stacom(&d, 0, 0) && hw.notices == 3 &&
          rdcu_comd_reccom(&d, 0) == 'R', "rearmed cause is consumed");
    check(rdcu_comd_enable(&d, 0, 0, 0, 0) == 1, "disable notification");
    receive(0, 'A', UR_LSR_PARITY);
    check(rdcu_comd_csetbrk(&d, 0) == ERROR(RXPARITY), "hold transmit while error pending");
    check(rdcu_comd_sndcom(&d, 0, 'P') == 0 && d.uart[0].cq.txcount == 1,
          "sndcom succeeds with an old parity error latched");
    check(rdcu_comd_reccom(&d, 0) == -1, "reccom pending error");
    check(!rdcu_comd_read(&d, 0, readback, sizeof(readback)), "block read on pending error");
    check(rdcu_comd_stacom(&d, 0, &status) == ERROR(RXPARITY) && status.cbInQue == 1,
          "stacom returns errors and receive count");
    check(rdcu_comd_cflush(&d, 0, 0) == 0 && rdcu_comd_cclrbrk(&d, 0) == 0,
          "clear transmit after testing the latched error");
    receive(0, 'B', 0);
    check(!rdcu_comd_stacom(&d, 0, 0), "stacom cleared errors");
    check(rdcu_comd_read(&d, 0, readback, sizeof(readback)) == 2 &&
          readback[0] == 'A' && readback[1] == 'B' && hw.notices == 3,
          "block read preserves order without notification");
    receive(0, 'C', 0);
    check(rdcu_comd_cflush(&d, 0, 1) == 0 && rdcu_comd_reccom(&d, 0) == -2,
          "flush receive queue");
    check(rdcu_comd_csetbrk(&d, 0) == 0 && (u->lcr & UR_LCR_BREAK), "set break");
    check(rdcu_comd_sndcom(&d, 0, '1') == 0, "send normal byte");
    check(rdcu_comd_ctx(&d, 0, 'I') == 0 && rdcu_comd_ctx(&d, 0, 'J') == 0x4000,
          "immediate transmit has one reserved slot");
    check(rdcu_comd_stacom(&d, 0, &status) == 0 && status.cbInQue == 0 &&
          status.cbOutQue == 1 &&
          (status.status & RDCU_CQ_CSTF_TXIM), "stacom transmit count and immediate state");
    saved = rdcu_comd_getdcb(&d, 0);
    dcb.Id = 0x80;
    dcb.BaudRate = 19200;
    check(rdcu_comd_setcom(&d, 0, &dcb) == 0 && u->divisor == 6,
          "setcom applies a new baud rate");
    check(saved && saved == rdcu_comd_getdcb(&d, 0) && saved->Id == 0 &&
          saved->BaudRate == 19200, "getdcb reflects successful setcom");
    dcb.BaudRate = 0;
    check(rdcu_comd_setcom(&d, 0, &dcb) == IE(BAUDRATE) && u->divisor == 6,
          "setcom error keeps active DCB");
    check(rdcu_comd_cclrbrk(&d, 0) == 0 && !(u->lcr & UR_LCR_BREAK) &&
          u->tx_count == 2 && u->sent[0] == 'I' && u->sent[1] == '1',
          "clear break restarts immediate byte then preserved queue");
    check(rdcu_comd_cextfcn(&d, 0, RDCU_CQ_SETXOFF) == 0 &&
          d.uart[0].cq.xoff_held, "SETXOFF holds output");
    hw.replace_irq = 1;
    check(queues(0, 2) == 0, "setque replaces open queues");
    check(rdcu_comd_reccom(&d, 0) == 'Q', "replacement queue receives the boundary IRQ");
    check(rdcu_comd_write(&d, 0, "234", 3) == 2, "block write returns partial count");
    receive(0, 'P', UR_LSR_PARITY);
    check(rdcu_comd_sndcom(&d, 0, '5') == (ERROR(TXFULL) | ERROR(RXPARITY)),
          "full sndcom returns accumulated errors");
    check(rdcu_comd_cflush(&d, 0, 0) == (ERROR(TXFULL) | ERROR(RXPARITY)) &&
          rdcu_comd_stacom(&d, 0, &status) == (ERROR(TXFULL) | ERROR(RXPARITY)) &&
          !status.cbOutQue,
          "flush output keeps error until stacom");
    check(rdcu_comd_cextfcn(&d, 0, RDCU_CQ_SETXON) == 0 &&
          !d.uart[0].cq.xoff_held, "SETXON resumes output");
    check(rdcu_comd_cextfcn(&d, 0, RDCU_CQ_CLRRTS) == 0 && !(u->mcr & 2), "CLRRTS");
    check(rdcu_comd_cextfcn(&d, 0, RDCU_CQ_SETRTS) == 0 && (u->mcr & 2), "SETRTS");
    check(rdcu_comd_cextfcn(&d, 0, RDCU_CQ_CLRDTR) == 0 && !(u->mcr & 1), "CLRDTR");
    check(rdcu_comd_cextfcn(&d, 0, RDCU_CQ_SETDTR) == 0 && (u->mcr & 1), "SETDTR");
    check(rdcu_comd_cextfcn(&d, 0, RDCU_COMD_RESETDEV) == 0 && (u->mcr & 3) == 3,
          "RESETDEV ignored on a UART");
    check(rdcu_comd_cextfcn(&d, 0, 99) == 0, "unknown extended code returns error word");
    receive(0, 'D', 0);
    check(queues(0, 1) == 0 && rdcu_comd_reccom(&d, 0) == -2,
          "open setque discards previous input");
    f = events->word;
    check(f && rdcu_comd_cevt(&d, 0, 0) == events && events->word == f &&
          rdcu_comd_cevtget(&d, 0, 0xFFFF) == f && !events->word,
          "cevt keeps pending events until cevtget");
    dcb.BaudRate = 9600;
    dcb.fBinary = 0;
    dcb.EofChar = 26;
    check(rdcu_comd_setcom(&d, 0, &dcb) == 0, "apply text mode");
    receive(0, 26, 0);
    check(!rdcu_comd_cevtget(&d, 0, 0xFFFF), "cevt masks future events");
    check(!rdcu_comd_read(&d, 0, readback, sizeof(readback)) &&
          rdcu_comd_reccom(&d, 0) == 26, "only reccom synthesizes EOF");
    accesses = hw.enters;
    check(!rdcu_comd_read(&d, 0, 0, 0) && !rdcu_comd_write(&d, 0, 0, 0) &&
          hw.enters == accesses, "zero-length blocks leave queue and UART alone");
    hw.flags = 0;
    check(rdcu_comd_stacom(&d, 0, 0) == 0 && !hw.flags,
          "exclusion preserves an initially clear IF");
    hw.flags = 0x200;
    u->tx_holding = 1;
    u->lose_tx = 1;
    check(rdcu_comd_sndcom(&d, 0, 'L') == 0, "queue with THR busy");
    u->tx_holding = 0;
    f = u->tx_count;
    rdcu_comd_tick(&d);
    check(u->tx_count == f + 1 && u->sent[f] == 'L',
          "dispatch timer restarts a lost transmit interrupt");
    hw.auto_tx = 1;
    check(rdcu_comd_trmcom(&d, 0) == 0, "close after transmit");
    check(rdcu_comd_enable(&d, 0, 1, 1, 1) == 1 && !d.uart[0].window,
          "a closed port answers notification with 1 and registers nothing");
    check(resident && rdcu_comd_getdcb(&d, 0) == resident &&
          resident->BaudRate == 9600, "getdcb keeps the same resident DCB after close");
    locked();
}

static void sharing(unsigned irqno, unsigned a, unsigned b)
{
    open_port(a);
    open_port(b);
    check(hw.users[irqno] == ((1u << a) | (1u << b)) && hw.installs[irqno] == 1 &&
          hw.vector[irqno] == 0x1111, "two ports share one installed vector");
    hw.edge_peer = b;
    check(rdcu_comd_trmcom(&d, a) == 0 && hw.users[irqno] == (1u << b) &&
          !hw.restores[irqno] && hw.vector[irqno] == 0x1111, "first close keeps shared vector");
    check(hw.deliveries[irqno] == 1 && !hw.idle_deliveries[irqno] &&
          rdcu_comd_reccom(&d, b) == 'S', "shared peer is serviced during OUT2 handoff");
    check(rdcu_comd_trmcom(&d, b) == 0 && !hw.users[irqno] &&
          hw.restores[irqno] == 1 && hw.vector[irqno] == 0x4321,
          "last close restores original vector only once");
    check(hw.deliveries[irqno] == 2 && hw.idle_deliveries[irqno] == 1,
          "last close delivers unidentified OUT2 edge before restoring vector");
}

static void switching(void)
{
    unsigned i, before;
    struct uart *u = &hw.uart[0];

    fresh(RDCU_COMD_STANDARD);
    hw.pic[0] &= (unsigned char)~(1u << 3);
    sharing(4, 0, 2);
    sharing(3, 1, 3);
    check(hw.last_dos && hw.pic[0] == 0xF7, "standard uses DOSX path and restores original bits");
    locked();

    fresh(RDCU_COMD_STANDARD);
    open_port(0);
    open_port(2);
    check(rdcu_comd_write(&d, 0, "FIFO", 4) == 4 && u->tx_holding == 4,
          "suspend starts with bytes already in TX FIFO");
    check(rdcu_comd_cextfcn(&d, 0, RDCU_CQ_SETXOFF) == 0 &&
          rdcu_comd_sndcom(&d, 0, 'A') == 0, "hold queued byte before switching");
    hw.auto_tx = 1;
    before = u->divisor;
    check(rdcu_comd_suspend(&d) && !u->ier && !(u->mcr & UR_MCR_OUT2) &&
          u->divisor == before && (u->mcr & 3) == 3 && !hw.users[4] &&
          hw.pic[0] == 0xFF && hw.restores[4] == 1, "suspend gates, unhooks and preserves settings");
    check(hw.idle_deliveries[4] == 2, "suspend delivers each OUT2 edge before handing off");
    check(!hw.tx_at_fall[0] && d.uart[0].cq.txcount == 1,
          "suspend drains hardware through TEMT and retains queued output");
    i = hw.io;
    rdcu_comd_tick(&d);
    check(rdcu_comd_suspend(&d) && i == hw.io, "paused timer and repeated suspend");
    u->lcr = UR_LCR_DLAB;
    u->mcr = 0;
    u->divisor = 123;
    u->ier = 4;
    u->fifo = 0;
    hw.reject_install = 2;
    check(!rdcu_comd_reactivate(&d) && d.suspended && !hw.users[4] &&
          u->lcr == UR_LCR_DLAB && u->ier == 4 && u->divisor == 123,
          "failed reactivation restores DOS registers and rolls back new hooks");
    hw.reject_remove = 0;
    check(!rdcu_comd_reactivate(&d) && d.suspended && hw.users[4] == 1 &&
          d.uart[0].hooked && !u->ier, "rejected retake rollback retains the quiet hook");
    check(!rdcu_comd_suspend(&d), "rollback with a live slot cannot report a clean handoff");
    hw.reject_remove = 0xFF;
    check(!rdcu_comd_reactivate(&d) && d.suspended && !hw.users[4] &&
          !d.uart[0].hooked && !d.uart[0].retaken && u->ier == 4 &&
          u->lcr == UR_LCR_DLAB, "failed retry releases the retained hook and restores DOS IER");
    hw.reject_remove = 0;
    check(!rdcu_comd_reactivate(&d) && hw.users[4] == 1 && !u->ier,
          "another removal rejection retains the hook");
    hw.reject_remove = 0xFF;
    check(rdcu_comd_suspend(&d) && d.suspended && !hw.users[4] &&
          !d.uart[0].hooked && !d.uart[0].retaken && u->ier == 4 &&
          u->lcr == UR_LCR_DLAB, "repeated suspend releases the retained hook and restores DOS IER");
    hw.reject_install = 0xFF;
    check(rdcu_comd_reactivate(&d) && !d.suspended && hw.users[4] == 5 &&
          u->ier && u->fifo && u->divisor == before && (u->mcr & 11) == 11 &&
          d.uart[0].cq.xoff_held && hw.last_dos, "reactivate retakes and rewrites registers");
    check(rdcu_comd_stacom(&d, 0, 0) == ERROR(OVERRUN) &&
          rdcu_comd_stacom(&d, 2, 0) == ERROR(OVERRUN), "gap reported for each UART");
    i = hw.io;
    check(rdcu_comd_reactivate(&d) && i == hw.io, "reactivate idempotent");
    check(rdcu_comd_cextfcn(&d, 0, RDCU_CQ_SETXON) == 0 &&
          u->tx_count == 5 && !memcmp(u->sent, "FIFOA", 5),
          "resume preserved queued output");
    hw.auto_tx = 1;
    check(rdcu_comd_trmcom(&d, 0) == 0 && rdcu_comd_trmcom(&d, 2) == 0,
          "standard ports close after switching");
    locked();

    fresh(RDCU_COMD_STANDARD);
    hw.pic[0] &= (unsigned char)~(1u << 4);
    d.host.line_ok = line_host;
    open_port(0);
    check(rdcu_comd_suspend(&d), "suspend before host refusal on reactivate");
    u->ier = 4;
    hw.refused_line = 4;
    before = hw.line_checks;
    check(!rdcu_comd_reactivate(&d) && d.suspended && !hw.users[4] &&
          u->ier == 4 && hw.line_checks == before + 1,
          "host refusal on reactivate leaves the UART suspended and restores DOS IER");
    locked();

    fresh(RDCU_COMD_STANDARD);
    check(rdcu_comd_suspend(&d) && rdcu_comd_reactivate(&d) &&
          !hw.io && !hw.quiet_hooks, "USB and LPT stubs have no standard-mode work");
    open_port(0);
    hw.reject_remove = 0;
    check(!rdcu_comd_suspend(&d) && !d.suspended && hw.users[4] == 1 && u->ier,
          "rejected suspend resumes still-owned UART");
    check(rdcu_comd_trmcom(&d, 0) == (int)INVALID && d.uart[0].open && u->ier,
          "rejected close retains ownership");
    hw.reject_remove = 0xFF;
    check(rdcu_comd_suspend(&d), "suspend before closing DOS-owned port");
    u->divisor = 123;
    u->ier = 4;
    i = hw.io;
    check(rdcu_comd_trmcom(&d, 0) == 0 && !d.uart[0].open && u->ier == 4 &&
          u->divisor == 123 && hw.io == i, "closing suspended UART leaves DOS settings");
    check(rdcu_comd_reactivate(&d) && !hw.users[4], "closed port stays unhooked on reactivate");
    locked();

    fresh(RDCU_COMD_ENHANCED);
    open_port(0);
    before = hw.quiet_hooks;
    check(rdcu_comd_suspend(&d) && rdcu_comd_reactivate(&d) &&
          hw.quiet_hooks == before && !hw.last_dos && u->ier,
          "enhanced mode leaves existing virtual hardware running");
    check(rdcu_comd_trmcom(&d, 0) == 0, "enhanced close");
    locked();
}

static void win30_parity(void)
{
    static const unsigned long queries[] = {0x82, 3, BASEIRQ(0x3F8, 4), BASEIRQ(0x3F8, 4)};
    struct rdcu_cq_comstat status;
    unsigned i;

    fresh(RDCU_COMD_STANDARD);
    d.host.win31 = 0;
    dcb.BaudRate = 2;
    open_port(0);
    check(rdcu_comd_getdcb(&d, 0)->BaudRate == 2 && hw.uart[0].divisor == 57600,
          "3.0 dispatch passes the host version for open and readback");
    dcb.StopBits = 2;
    dcb.ByteSize = 5;
    check(rdcu_comd_setcom(&d, 0, &dcb) == 0 && rdcu_comd_getdcb(&d, 0)->StopBits == 2,
          "3.0 dispatch uses the same DCB rules for live sets");
    dcb.StopBits = 0;
    dcb.ByteSize = 8;
    check(rdcu_comd_setcom(&d, 0, &dcb) == 0, "restore eight-bit framing before receiving");
    check(rdcu_comd_suspend(&d) && rdcu_comd_reactivate(&d) &&
          rdcu_comd_stacom(&d, 0, &status) == 0 && !status.cbInQue,
          "3.0 idle retake reports no overrun");
    for (i = 0; i < 4; i++)
        check(rdcu_comd_cextfcn(&d, 0, 8 + (int)i) == 0,
              "3.0 open UART escapes 8 through 11 return an empty error word");

    for (i = 0; i <= sizeof rx[0]; i++)
        receive(0, 'S', 0);
    check(rdcu_comd_suspend(&d) && rdcu_comd_reactivate(&d),
          "3.0 retakes the port with software receive overflow pending");
    for (i = 0; i < 4; i++)
        check(rdcu_comd_cextfcn(&d, 0, 8 + (int)i) == ERROR(RXOVER),
              "3.0 escapes 8 through 11 return the pending error without clearing it");
    check(rdcu_comd_stacom(&d, 0, &status) == ERROR(RXOVER) &&
          status.cbInQue == sizeof rx[0] && rdcu_comd_reccom(&d, 0) == 'S',
          "3.0 retake retains the full queue's error and data");
    check(rdcu_comd_cflush(&d, 0, 1) == 0, "drain the queue before testing UART errors");
    receive(0, 'H', UR_LSR_OVERRUN);
    check(rdcu_comd_stacom(&d, 0, &status) == ERROR(OVERRUN) &&
          status.cbInQue == 1 && rdcu_comd_reccom(&d, 0) == 'H',
          "3.0 reports a UART line-status overrun after retake");
    check(rdcu_comd_trmcom(&d, 0) == 0, "close the 3.0 UART");
    locked();

    fresh(RDCU_COMD_STANDARD);
    open_port(0);
    receive(0, 'H', UR_LSR_OVERRUN);
    for (i = 0; i < 4; i++)
        check(rdcu_comd_cextfcn(&d, 0, 8 + (int)i) == queries[i],
              "3.1 open UART keeps each full query result even with an error pending");
    locked();
}

static void block_io(void)
{
    static char input[65], output[65], result[65], data[65];
    struct rdcu_comd_queues q;
    unsigned i;

    fresh(RDCU_COMD_REAL);
    for (i = 0; i < sizeof(data); i++)
        data[i] = (char)i;
    q.rx = input;
    q.tx = output;
    q.rxsize = q.txsize = sizeof(data);
    check(rdcu_comd_setque(&d, 0, &q) == 0 && rdcu_comd_inicom(&d, 0, &dcb) == 0,
          "open UART with multi-chunk queues");
    open_port(1);
    check(rdcu_comd_csetbrk(&d, 0) == 0, "hold block transmit");
    hw.block_mode = 1;
    check(rdcu_comd_write(&d, 0, data, sizeof(data)) == sizeof(data) &&
          !memcmp(data, output, sizeof(data)), "multi-chunk write preserves data");
    hw.block_mode = 0;
    check(hw.block_max <= 16 && hw.block_peer == 4 && d.uart[1].cq.rxcount == 4,
          "block write releases exclusion for peer UART between chunks");
    check(rdcu_comd_cflush(&d, 1, 1) == 0, "clear peer queue before block read");

    for (i = 0; i < sizeof(data); i++)
        rdcu_cq_rx(&d.uart[0].cq, (unsigned char)data[i], 0);
    hw.block_mode = 2;
    hw.block_progress = hw.block_max = hw.block_peer = 0;
    check(rdcu_comd_read(&d, 0, result, sizeof(result)) == sizeof(result) &&
          !memcmp(data, result, sizeof(data)), "multi-chunk read preserves data");
    hw.block_mode = 0;
    check(hw.block_max <= 16 && hw.block_peer == 4 && d.uart[1].cq.rxcount == 4,
          "block read releases exclusion for peer UART between chunks");

    for (i = 0; i < 32; i++)
        rdcu_cq_rx(&d.uart[0].cq, (unsigned char)data[i], 0);
    hw.block_parity = 1;
    check(rdcu_comd_read(&d, 0, result, sizeof(result)) == 32 &&
          !memcmp(data, result, 32) && !hw.block_parity && d.uart[0].cq.rxcount == 1,
          "same-UART parity IRQ leaves the block read snapshot intact");
    check(rdcu_comd_stacom(&d, 0, 0) == ERROR(RXPARITY) &&
          rdcu_comd_reccom(&d, 0) == 'P', "stacom reports parity and the new byte stays queued");
    locked();
}

static void block_notifications(void)
{
    static char input[32], output[32], result[32], data[32];
    struct rdcu_comd_queues q;
    unsigned i;

    fresh(RDCU_COMD_REAL);
    for (i = 0; i < sizeof(data); i++)
        data[i] = (char)i;
    q.rx = input;
    q.tx = output;
    q.rxsize = q.txsize = sizeof(data);
    check(rdcu_comd_setque(&d, 0, &q) == 0 && rdcu_comd_inicom(&d, 0, &dcb) == 0,
          "open UART for block notification tests");
    check(rdcu_comd_enable(&d, 0, 0x4142, RDCU_CQ_TRIG_NONE, 0),
          "arm transmit-empty notification");
    /* The IRQ sends the first chunk. The next enqueue rearms CN_TRANSMIT
       while the hardware FIFO is still full. */
    hw.block_notify = RDCU_CQ_CN_TRANSMIT;
    check(rdcu_comd_write(&d, 0, data, sizeof(data)) == sizeof(data) &&
          !hw.block_notify && hw.uart[0].tx_count == 16 && d.uart[0].cq.txcount == 16,
          "same-UART IRQ sends the first write chunk");
    check(hw.notices == 1 && hw.id == 0 && hw.window == 0x4142 &&
          hw.cause == RDCU_CQ_CN_TRANSMIT,
          "block write preserves the transmit cause across chunks");
    check(!rdcu_comd_stacom(&d, 0, 0) && hw.notices == 1,
          "block write posts the transmit cause once");

    check(rdcu_comd_reccom(&d, 0) == 'N', "consume the byte that prompted the transmit IRQ");
    for (i = 0; i < sizeof(data); i++)
        rdcu_cq_rx(&d.uart[0].cq, (unsigned char)data[i], 0);
    check(rdcu_comd_enable(&d, 0, 0x4142, 17, RDCU_CQ_TRIG_NONE),
          "arm receive notification above the remaining first-chunk count");
    /* After the first read the new byte reaches the trigger. The
       second read lowers the count below the trigger again. */
    hw.block_notify = RDCU_CQ_CN_RECEIVE;
    check(rdcu_comd_read(&d, 0, result, sizeof(result)) == sizeof(result) &&
          !memcmp(data, result, sizeof(data)) && !hw.block_notify && d.uart[0].cq.rxcount == 1,
          "same-UART receive IRQ leaves the original read snapshot intact");
    check(hw.notices == 2 && hw.id == 0 && hw.window == 0x4142 &&
          hw.cause == RDCU_CQ_CN_RECEIVE,
          "block read preserves the receive cause across chunks");
    check(rdcu_comd_reccom(&d, 0) == 'N' && hw.notices == 2,
          "block read posts the receive cause once");
    locked();
}

static void rejected_close_rx(void)
{
    fresh(RDCU_COMD_REAL);
    open_port(0);
    check(rdcu_comd_enable(&d, 0, 0x4142, 1, RDCU_CQ_TRIG_NONE),
          "arm receive notification before close");
    receive(0, 'R', 0);
    check(d.uart[0].cq.rxcount == 1 && d.uart[0].cq.due == RDCU_CQ_CN_RECEIVE &&
          !hw.notices, "close starts with unread input and a deferred receive cause");
    hw.reject_remove = 0;
    check(rdcu_comd_trmcom(&d, 0) == (int)INVALID && d.uart[0].open &&
          d.uart[0].cq.rxcount == 1 && d.uart[0].cq.due == RDCU_CQ_CN_RECEIVE &&
          !hw.notices, "rejected close preserves input and pending receive cause");
    check(rdcu_comd_reccom(&d, 0) == 'R' && hw.notices == 1 && hw.id == 0 &&
          hw.window == 0x4142 && hw.cause == RDCU_CQ_CN_RECEIVE,
          "read after rejected close returns the byte and posts its notice");
    receive(0, 'S', 0);
    hw.reject_remove = 0xFF;
    check(rdcu_comd_trmcom(&d, 0) == 0 && !d.uart[0].cq.rxcount &&
          !d.uart[0].cq.due && hw.notices == 1,
          "successful close drops unread input and its pending notice");
    locked();
}

static void close_rx_flow(void)
{
    struct uart *u = &hw.uart[0];
    struct rdcu_cq *cq = &d.uart[0].cq;

    fresh(RDCU_COMD_REAL);
    dcb.fInX = dcb.fDtrflow = dcb.fRtsflow = 1;
    dcb.XoffLim = 7;
    open_port(0);
    hw.auto_tx = 1;
    check(rdcu_comd_enable(&d, 0, 0x4142, 1, RDCU_CQ_TRIG_NONE),
          "arm notification for throttled input");
    receive(0, 'R', 0);
    check(u->tx_count == 1 && u->sent[0] == 0x13 &&
          !(u->mcr & (UR_MCR_DTR | UR_MCR_RTS)),
          "receive flow sends XOFF and drops DTR and RTS before close");

    hw.reject_remove = 0;
    hw.out2_rises[0] = 0;
    check(rdcu_comd_trmcom(&d, 0) == (int)INVALID && d.uart[0].open &&
          cq->rxcount == 1 && cq->due == RDCU_CQ_CN_RECEIVE && !hw.notices,
          "rejected close retains throttled input and its notice");
    check(u->tx_count == 3 && u->sent[1] == 0x11 && u->sent[2] == 0x13 &&
          !(u->mcr & (UR_MCR_DTR | UR_MCR_RTS)),
          "rejected close restores software and DTR/RTS backpressure");
    check(hw.out2_rises[0] == 1 &&
          !(hw.mcr_at_out2_rise[0] & (UR_MCR_DTR | UR_MCR_RTS)) && !u->ier_at_out2_rise,
          "rejected close raises OUT2 with DTR and RTS low and IER disabled");

    hw.reject_remove = 0xFF;
    check(rdcu_comd_trmcom(&d, 0) == 0 && u->tx_count == 4 &&
          u->sent[3] == 0x11 && !hw.tx_at_fall[0] && !hw.users[4],
          "successful close drains the owed XON before dropping OUT2");
    check(!cq->rxcount && !cq->due && !hw.notices,
          "successful close discards throttled input and its notice");
    locked();
}

static void close_saved_software_flow(int stall_cts)
{
    struct uart *u = &hw.uart[0];
    struct rdcu_cq *cq = &d.uart[0].cq;
    unsigned before_read;

    fresh(RDCU_COMD_REAL);
    dcb.fInX = dcb.fOutxCtsFlow = 1;
    dcb.CtsTimeout = 10;
    dcb.XoffLim = 7;
    dcb.XonChar = 0x21;
    dcb.XoffChar = 0x23;
    open_port(0);
    hw.auto_tx = 1;
    receive(0, 'R', 0);
    check(u->tx_count == 1 && u->sent[0] == 0x23,
          "initial XOFF reaches the UART before the DCB changes");
    dcb.fInX = 0;
    dcb.XonChar = 0x11;
    dcb.XoffChar = 0x13;
    check(rdcu_comd_setcom(&d, 0, &dcb) == 0, "change software flow settings");
    if (stall_cts) {
        u->msr &= ~UR_MSR_CTS;
        u->modem_irq = 1;
        irq(0);
    }

    hw.reject_remove = 0;
    check(rdcu_comd_trmcom(&d, 0) == (int)INVALID && cq->rxcount == 1,
          "close with changed software flow settings is rejected");
    if (stall_cts) {
        check(u->tx_count == 1, "CTS holds the close-generated XON during drain");
        check(rdcu_comd_stacom(&d, 0, 0) == ERROR(CTSTO), "clear close CTS timeout");
        u->msr |= UR_MSR_CTS;
        u->modem_irq = 1;
        irq(0);
        check(u->tx_count == 1 && cq->rxcount == 1,
              "CTS recovery sends no close-generated XON before the read");
        before_read = 1;
    } else {
        check(u->tx_count == 3 && u->sent[1] == 0x21 && u->sent[2] == 0x23,
              "rollback resends the original XOFF after the close XON");
        before_read = 3;
    }
    check(rdcu_comd_reccom(&d, 0) == 'R', "read the byte held across close rollback");
    check(u->tx_count == before_read + 1 && u->sent[before_read] == 0x21,
          "reading to XonLim sends the original owed XON");
    locked();
}

static void close_queued_xoff(void)
{
    struct uart *u = &hw.uart[0];
    struct rdcu_cq *cq = &d.uart[0].cq;
    unsigned before_close;

    fresh(RDCU_COMD_REAL);
    u->msr &= ~UR_MSR_CTS;
    dcb.fInX = dcb.fOutxCtsFlow = 1;
    dcb.CtsTimeout = 10;
    dcb.XoffLim = 7;
    dcb.XonChar = 0x21;
    dcb.XoffChar = 0x23;
    open_port(0);
    hw.auto_tx = 1;
    receive(0, 'R', 0);
    check(cq->flow == RDCU_CQ_FLOW_XOFF && cq->flowc == 0x23 && !u->tx_count,
          "CTS low keeps the original XOFF queued before close");
    dcb.XoffChar = 0x13;
    check(rdcu_comd_setcom(&d, 0, &dcb) == 0, "change the XOFF character while CTS is low");

    before_close = hw.quiet_hooks;
    hw.reject_remove = 0;
    check(rdcu_comd_trmcom(&d, 0) == (int)INVALID && hw.quiet_hooks == before_close + 1 &&
          d.uart[0].open && cq->rxcount == 1 && !u->tx_count,
          "vector handback rejects close while CTS still holds output");
    u->msr |= UR_MSR_CTS;
    u->modem_irq = 1;
    irq(0);
    check(u->tx_count == 1 && u->sent[0] == 0x23,
          "CTS recovery sends the original queued XOFF after rejected close");
    check(rdcu_comd_reccom(&d, 0) == 'R' && u->tx_count == 2 && u->sent[1] == 0x21,
          "reading the input releases the recovered software throttle");
    locked();
}

static void partial_suspend(void)
{
    struct uart *a = &hw.uart[0], *b = &hw.uart[1];

    fresh(RDCU_COMD_STANDARD);
    open_port(0);
    open_port(1);
    hw.reject_install = 0;
    hw.reject_remove = 1;
    check(!rdcu_comd_suspend(&d) && d.suspended &&
          !d.uart[0].hooked && !hw.users[4] && !a->ier &&
          d.uart[1].hooked && !d.uart[1].paused && !d.uart[1].retaken &&
          hw.users[3] == 2 && b->ier,
          "blocked reactivation leaves a detached UART and a live UART");
    a->ier = 4;
    a->divisor = 123;
    b->tx_holding = 1;
    hw.auto_tx = 1;
    hw.reject_remove = 0xFF;
    check(rdcu_comd_suspend(&d) && d.suspended &&
          d.uart[1].paused && !d.uart[1].hooked && !hw.users[3] && !b->ier &&
          b->out2_falls == 2 && !hw.tx_at_fall[1] && hw.restores[3] == 1 &&
          !d.uart[0].hooked && !hw.users[4] && hw.installs[4] == 1 &&
          a->ier == 4 && a->divisor == 123,
          "suspend retries the live UART while its detached peer stays with DOS");
    hw.reject_install = 0xFF;
    check(rdcu_comd_reactivate(&d) && !d.suspended &&
          hw.users[4] == 1 && hw.users[3] == 2 && a->ier && b->ier,
          "both UARTs reactivate after the retried handoff");
    locked();
}

static void mixed_suspend(void)
{
    struct uart *a = &hw.uart[0], *c = &hw.uart[2];

    fresh(RDCU_COMD_STANDARD);
    open_port(0);
    open_port(1);
    open_port(2);
    hw.auto_tx = 1;
    hw.reject_remove = 2;
    hw.reject_install = 0;
    check(!rdcu_comd_suspend(&d) && d.suspended && !d.uart[0].hooked &&
          !d.uart[1].hooked && d.uart[2].hooked,
          "mixed set: two detached UARTs and a live one");
    a->ier = 4;
    a->divisor = 123;
    hw.reject_install = 1;
    hw.reject_remove = 0;
    check(!rdcu_comd_reactivate(&d) && d.suspended && d.uart[0].hooked &&
          d.uart[0].retaken && !d.uart[1].hooked && d.uart[2].hooked && !a->ier,
          "mixed set: a quiet retained hook, a blocked detached UART and a live one");
    hw.reject_remove = 0;
    check(!rdcu_comd_suspend(&d) && d.uart[0].retaken && !d.uart[2].hooked &&
          d.uart[2].paused && !c->ier && !a->ier,
          "retry drains and releases the live UART but reports the retained hook");
    hw.reject_remove = 0xFF;
    check(rdcu_comd_suspend(&d) && !d.uart[0].hooked && !d.uart[0].retaken &&
          a->ier == 4 && a->divisor == 123 && !d.uart[1].hooked,
          "retry then releases the retained hook and restores the DOS IER");
    hw.reject_install = 0xFF;
    check(rdcu_comd_reactivate(&d) && !d.suspended,
          "the whole mixed set reactivates");
    locked();
}

static void handoff_timeouts(void)
{
    struct uart *u = &hw.uart[0];
    unsigned long start;

    fresh(RDCU_COMD_STANDARD);
    open_port(0);
    /* Each guard lock exit adds one synthetic clock step to the model. */
    hw.clock_step = 1000;
    check(rdcu_comd_write(&d, 0, "TX", 2) == 2 && u->tx_holding == 2,
          "queue bytes in stalled hardware before suspend");
    check(!rdcu_comd_suspend(&d) && !d.suspended && hw.now >= 30000 &&
          hw.now < 36000 && hw.users[4] == 1 && u->tx_holding == 2 && !u->out2_falls,
          "suspend timeout preserves hardware TX and ownership");
    hw.auto_tx = 1;
    hw.stalled_irq = 4;
    check(rdcu_comd_trmcom(&d, 0) == (int)INVALID && d.uart[0].open &&
          hw.users[4] == 1 && (u->mcr & UR_MCR_OUT2) && !d.uart[0].cq.discard_rx,
          "unserviced OUT2 edge prevents vector handback");
    hw.stalled_irq = 0xFF;
    check(rdcu_comd_trmcom(&d, 0) == 0 && !hw.users[4],
          "close retries after IRQ delivery returns");
    locked();

    fresh(RDCU_COMD_STANDARD);
    open_port(0);
    open_port(1);
    hw.clock_step = 1000;
    hw.auto_tx = 1;
    hw.irq_delay[4] = 15000;
    hw.irq_delay[3] = 10000;
    check(rdcu_comd_write(&d, 0, "TX", 2) == 2, "queue output before timed suspend");
    start = hw.now;
    hw.tx_ready = start + 10000;
    check(!rdcu_comd_suspend(&d) && !d.suspended && hw.now - start >= 30000 &&
          hw.now - start < 40000 && hw.handoff_at[0] - start >= 10000 &&
          hw.handoff_at[1] - hw.handoff_at[0] >= 15000 && hw.deliveries[4] == 1 &&
          hw.users[4] == 1 && hw.users[3] == 2 && u->ier && hw.uart[1].ier,
          "suspend shares the deadline across TX drain and both UART handoffs");
    locked();

    fresh(RDCU_COMD_REAL);
    open_port(0);
    hw.clock_step = 1000;
    hw.stalled_irq = 4;
    check(rdcu_comd_sndcom(&d, 0, 'X') == 0, "queue byte before timed close");
    start = hw.now;
    check(rdcu_comd_trmcom(&d, 0) == (int)INVALID && hw.now - start >= 30000 &&
          hw.now - start < 34000 && hw.handoff_at[0] - start >= 30000 &&
          hw.users[4] == 1 && d.uart[0].open && u->ier,
          "close uses the expired TX deadline for IRQ handoff");
    locked();
}

static void draining(void)
{
    struct uart *u = &hw.uart[0];
    unsigned long start;

    fresh(RDCU_COMD_REAL);
    hw.fifo[0] = 0;
    open_port(0);
    hw.clock_step = 1;
    hw.auto_tx = 1;
    hw.now = ULONG_MAX - 2;
    check(rdcu_comd_write(&d, 0, "ABC", 3) == 3, "queue block before close");
    check(rdcu_comd_trmcom(&d, 0) == 0 && u->tx_count == 3 &&
          !memcmp(u->sent, "ABC", 3) && !hw.tx_at_fall[0] && !hw.users[4] &&
          hw.now < 20, "trmcom drains through TEMT across clock wrap");
    locked();

    fresh(RDCU_COMD_REAL);
    hw.fifo[0] = 0;
    open_port(0);
    hw.clock_step = 16000;
    hw.auto_tx = 1;
    check(rdcu_comd_write(&d, 0, "PACE", 4) == 4, "queue paced output");
    check(rdcu_comd_trmcom(&d, 0) == 0 && u->tx_count == 4 &&
          hw.now > 30000, "transmit progress restarts the no-progress deadline");
    locked();

    fresh(RDCU_COMD_REAL);
    hw.clock_step = 1;
    u->msr &= ~UR_MSR_CTS;
    dcb.fOutxCtsFlow = 1;
    dcb.CtsTimeout = 4;
    open_port(0);
    check(rdcu_comd_sndcom(&d, 0, 'T') == 0, "held byte queued for close");
    check(rdcu_comd_trmcom(&d, 0) == RDCU_COMD_CLOSE_TIMEOUT && !u->tx_count &&
          hw.now < 20 && !d.uart[0].open && !(u->mcr & 3) && !hw.users[4],
          "DCB timeout frees held port promptly");
    locked();

    fresh(RDCU_COMD_REAL);
    dcb.fInX = dcb.fOutX = 1;
    dcb.XoffLim = 8;
    open_port(0);
    u->tx_holding = 1;
    check(rdcu_comd_sndcom(&d, 0, 'Q') == 0, "queue byte before close under RX traffic");
    hw.close_rx = hw.auto_tx = 1;
    check(rdcu_comd_trmcom(&d, 0) == 0 && hw.xoff_seen && hw.xon_seen &&
          !hw.close_rx && u->tx_count == 1 && u->sent[0] == 'Q',
          "close processes XON and XOFF without generating fresh XOFF for ordinary RX");
    locked();

    fresh(RDCU_COMD_REAL);
    dcb.fOutX = 1;
    open_port(0);
    u->tx_holding = 1;
    check(rdcu_comd_sndcom(&d, 0, 'L') == 0 && d.uart[0].cq.txcount == 1,
          "last byte starts in the software queue");
    /* The fourth window delivers XON and the byte reaches the wire
       before close observes the empty queue. OUT2 takes two windows. */
    hw.close_rx = hw.auto_tx = hw.tx_completes_in_window = 1;
    hw.clock_step = 7000;
    hw.irq_delay[4] = 14000;
    /* RX deliveries precede the OUT2 transition that timestamps the edge. */
    hw.now = start = hw.irq_delay[4];
    check(rdcu_comd_trmcom(&d, 0) == 0 && u->tx_count == 1 &&
          u->sent[0] == 'L' && !hw.tx_at_fall[0] && hw.idle_deliveries[4] == 1 &&
          hw.handoff_at[0] - start == 28000 &&
          hw.now - hw.handoff_at[0] >= hw.irq_delay[4] && !hw.users[4],
          "final transmit progress renews the close IRQ deadline");
    locked();

    fresh(RDCU_COMD_REAL);
    open_port(0);
    hw.clock_step = 1000;
    check(rdcu_comd_sndcom(&d, 0, 'N') == 0, "byte sent into stalled hardware");
    check(rdcu_comd_trmcom(&d, 0) == RDCU_COMD_CLOSE_TIMEOUT &&
          hw.handoff_at[0] >= 30000 && hw.handoff_at[0] < 34000 && !hw.users[4],
          "stalled shifter uses DDK no-progress timeout");
    locked();
}

static void notification_rearm(void)
{
    struct uart *u = &hw.uart[0];

    fresh(RDCU_COMD_REAL);
    open_port(0);
    check(rdcu_comd_enable(&d, 0, 0x4142, 1, 0), "enable queue notifications");
    u->tx_holding = 1;
    check(!rdcu_comd_sndcom(&d, 0, 'A') && !hw.notices, "queue first busy byte");
    u->tx_holding = 0;
    u->thre_irq = 1;
    irq(0);
    check(u->tx_count == 1 && !hw.notices && u->tx_holding &&
          d.uart[0].cq.due == RDCU_CQ_CN_TRANSMIT, "IRQ queues transmit cause");
    check(!rdcu_comd_sndcom(&d, 0, 'B') && d.uart[0].cq.txcount == 1 &&
          hw.notices == 1 && hw.cause == RDCU_CQ_CN_TRANSMIT,
          "busy sndcom preserves the pending transmit cause");

    (void)rdcu_comd_cevt(&d, 0, RDCU_CQ_EV_TXEMPTY);
    receive(0, 'C', 0);
    u->tx_holding = 0;
    check(rdcu_comd_reccom(&d, 0) == 'C' && !d.uart[0].cq.rxcount &&
          hw.notices == 2 && (hw.cause & RDCU_CQ_CN_RECEIVE),
          "last-byte reccom preserves the pending receive cause");
    check(hw.cause == (RDCU_CQ_CN_RECEIVE | RDCU_CQ_CN_TRANSMIT | RDCU_CQ_CN_EVENT),
          "reccom combines preserved and newly raised causes");
    check(!rdcu_comd_stacom(&d, 0, 0) && hw.notices == 2,
          "merged causes are posted only once");

    check(!rdcu_comd_sndcom(&d, 0, 'D'), "queue byte while UART is busy again");
    u->tx_holding = 0;
    u->thre_irq = 1;
    irq(0);
    u->tx_holding = 0;
    check(!rdcu_comd_sndcom(&d, 0, 'E') && u->tx_count == 4 &&
          hw.notices == 3 && hw.cause == RDCU_CQ_CN_TRANSMIT,
          "same cause before and during one task call is posted once");
    locked();
}

static void frozen_timer(void)
{
    unsigned long started, resident;

    fresh(RDCU_COMD_REAL);
    open_port(0);
    hw.freeze_system_time = 1;
    hw.clock_step = 1000;
    resident = hw.now;
    started = hw.wait_time;
    check(!rdcu_comd_sndcom(&d, 0, 'B'), "queue byte with frozen timer");
    check(rdcu_comd_trmcom(&d, 0) == RDCU_COMD_CLOSE_TIMEOUT &&
          hw.wait_time - started >= 30000 && hw.now == resident && !hw.users[4],
          "close deadline advances with frozen SYSTEM time");
    locked();

    fresh(RDCU_COMD_REAL);
    hw.freeze_system_time = 1;
    hw.wait_time = 50000;
    hw.clock_step = 100;
    hw.uart[0].msr &= ~UR_MSR_CTS;
    dcb.fOutxCtsFlow = 1;
    dcb.CtsTimeout = 1000;
    open_port(0);
    check(d.uart[0].cq.since[0] >= 50000 &&
          !rdcu_comd_sndcom(&d, 0, 'C'), "CTS hold is stamped in BIOS time");
    started = hw.wait_time;
    check(rdcu_comd_trmcom(&d, 0) == RDCU_COMD_CLOSE_TIMEOUT &&
          hw.wait_time - started >= 600 && hw.wait_time - started < 1400 &&
          !hw.now && !hw.users[4] && !hw.uart[0].tx_count,
          "finite CTS timeout expires with the SYSTEM clock frozen");
    locked();

    fresh(RDCU_COMD_STANDARD);
    open_port(0);
    hw.freeze_system_time = 1;
    hw.clock_step = 1000;
    hw.stalled_irq = 4;
    resident = hw.now;
    started = hw.wait_time;
    check(!rdcu_comd_suspend(&d) && hw.wait_time - started >= 30000 &&
          hw.now == resident && hw.users[4],
          "IRQ handoff deadline advances with frozen SYSTEM time");
    hw.uart[0].shift_busy = 1;
    started = hw.wait_time;
    check(!rdcu_comd_suspend(&d) && hw.wait_time - started >= 30000 &&
          hw.now == resident && hw.users[4],
          "suspend drain deadline advances with frozen SYSTEM time");
    locked();
}

static void shutdown(void)
{
    struct uart *a = &hw.uart[0], *b = &hw.uart[1], *c = &hw.uart[2];
    unsigned long started;

    fresh(RDCU_COMD_REAL);
    open_port(0);
    open_port(2);
    hw.clock_step = 1000;
    hw.stalled_irq = 4;
    check(rdcu_comd_trmcom(&d, 0) == (int)INVALID && hw.users[4] == 5,
          "stalled PIC leaves shared hook after normal close");
    check(rdcu_comd_enable(&d, 0, 1, 1, RDCU_CQ_TRIG_NONE),
          "arm notification before unload");
    check(!rdcu_comd_sndcom(&d, 0, 'U') && !(inb_model(a, a->base + UR_LSR) & UR_LSR_TEMT),
          "unload starts with a busy transmitter");
    receive(0, 'R', 0);
    started = hw.wait_time;
    rdcu_comd_shutdown(&d, 0);
    check(hw.detaches == 1 && !hw.users[4] && hw.restores[4] == 1 &&
          hw.vector[4] == 0x4321 && hw.pic[0] == 0xFF,
          "shutdown restores the shared vector and mask");
    check(hw.wait_time - started <= 2000 && !a->ier && !c->ier &&
          !(a->mcr & 3) && !(c->mcr & 3) && !d.uart[0].open && !d.uart[2].open,
          "shutdown quiesces both UARTs without a drain");
    check(!hw.notices && !d.uart[0].window && !d.uart[2].window,
          "shutdown suppresses a pending notification");
    locked();

    fresh(RDCU_COMD_STANDARD);
    open_port(0);
    open_port(1);
    check(rdcu_comd_suspend(&d), "detach both UARTs before failed retake");
    a->ier = 4;
    a->lcr = UR_LCR_DLAB;
    b->ier = 2;
    b->divisor = 123;
    hw.reject_install = 1;
    hw.reject_remove = 0;
    check(!rdcu_comd_reactivate(&d) && d.uart[0].retaken && !a->ier &&
          !d.uart[1].hooked, "prepare quiet retake and detached DOS port");
    rdcu_comd_shutdown(&d, 0);
    check(!hw.users[4] && a->ier == 4 && a->lcr == UR_LCR_DLAB,
          "shutdown restores the quiet retake DOS IER");
    check(b->ier == 2 && b->divisor == 123,
          "shutdown leaves a detached DOS port alone");
    locked();
}

static void bios_clock(void)
{
    struct rdcu_comd_clock clock = {0, 0};
    unsigned long started;

    check(rdcu_comd_bios_elapsed(0x1800AFUL, 0) == 55 &&
          rdcu_comd_bios_elapsed(0x1800AEUL, 2) == 220 &&
          rdcu_comd_bios_elapsed(0x180090UL, 31) == 63 * 55,
          "BIOS tick conversion advances across midnight");
    check(rdcu_comd_bios_elapsed(100, 103) == 165 &&
          rdcu_comd_bios_elapsed(103, 103) == 0, "BIOS tick conversion within a day");
    check(rdcu_comd_bios_elapsed(0x17FCAFUL, 0) == 0 &&
          rdcu_comd_bios_elapsed(0x1800AFUL, 1024) == 0 &&
          rdcu_comd_bios_elapsed(0x1800B0UL, 0) == 0,
          "BIOS midnight rollover requires both counts inside the window");

    fresh(RDCU_COMD_REAL);
    hw.clock_step = 0;
    started = hw.now = rdcu_comd_clock_update(&clock, 1001);
    hw.uart[0].msr &= ~UR_MSR_CTS;
    dcb.fOutxCtsFlow = 1;
    dcb.CtsTimeout = 110;
    open_port(0);
    check(!rdcu_comd_sndcom(&d, 0, 'C'), "queue byte under an active CTS hold");
    hw.now = rdcu_comd_clock_update(&clock, 1000);
    rdcu_comd_tick(&d);
    check(d.uart[0].cq.hold && !d.uart[0].cq.timed && hw.now == started,
          "backward BIOS clock correction does not expire an active CTS hold");
    hw.now = rdcu_comd_clock_update(&clock, 1001);
    rdcu_comd_tick(&d);
    check(hw.now - started == 55 && !d.uart[0].cq.timed,
          "forward BIOS ticks resume from the corrected count");
    hw.now = rdcu_comd_clock_update(&clock, 1002);
    rdcu_comd_tick(&d);
    check(hw.now - started == 110 && rdcu_comd_stacom(&d, 0, 0) == ERROR(CTSTO),
          "CTS hold expires after the remaining forward ticks");
    locked();
}

static void expired_ids(void)
{
    static const unsigned masks[] = { 0, 1, 0x0084, 0x3FFF, 0xFFFF };
    static const int escapes[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 32767, -1 };
    struct rdcu_comd_events *events, *other;
    struct rdcu_cq_comstat status;
    unsigned i, id, io, sent_count;
    int queue;

    fresh(RDCU_COMD_STANDARD);
    d.host.win31 = 0;
    hw.uart[0].msr = 0x30;
    open_port(0);
    events = rdcu_comd_cevt(&d, 0, 0xFFFF);
    receive(0, 'E', 0);
    open_port(1);
    check(rdcu_comd_trmcom(&d, 0) == 0 && rdcu_comd_trmcom(&d, 1) == 0,
          "release both UARTs before using stale IDs");
    io = hw.io;
    other = rdcu_comd_cevt(&d, 0x201, 0xFFFF);
    check(other && other != events && !other->word && other->modem == 0xB0,
          "closed ports have distinct resident event blocks");
    for (id = 0; id <= 0x100; id += 0x100) {
        for (i = 0; i < sizeof masks / sizeof masks[0]; i++) {
            struct rdcu_comd_events *result = rdcu_comd_cevt(&d, id, masks[i]);

            check(result && result == events && result->word == RDCU_CQ_EV_RXCHAR,
                  "stale ID returns the resident event word");
            check(result && result->modem == 0x30,
                  "stale ID returns the last modem status");
            check(rdcu_comd_cevtget(&d, id, masks[i] & ~RDCU_CQ_EV_RXCHAR) ==
                  RDCU_CQ_EV_RXCHAR && events->word == RDCU_CQ_EV_RXCHAR,
                  "stale ID reads the resident event word and keeps unrequested bits");
        }
        for (i = 0; i < sizeof escapes / sizeof escapes[0]; i++)
            check(rdcu_comd_cextfcn(&d, id, escapes[i]) == 0,
                  "stale ID returns zero for every escape");
        for (queue = -1; queue <= 2; queue++)
            check(rdcu_comd_cflush(&d, id, queue) == 0,
                  "stale ID flush returns zero for every queue");
        check(rdcu_comd_csetbrk(&d, id) == 0 && rdcu_comd_cclrbrk(&d, id) == 0,
              "stale ID break calls return zero");
        check(rdcu_comd_ctx(&d, id, 128) == (id ? 0x4000 : 0),
              "first stale immediate byte occupies the slot across aliases and flushes");
        check(rdcu_comd_ctx(&d, id, 255) == 0x4000,
              "a second stale immediate byte returns busy");
        check(rdcu_comd_stacom(&d, id, 0) == 0,
              "stale ID status-only read returns zero");
    }
    memset(&status, 0xA5, sizeof(status));
    check(rdcu_comd_stacom(&d, 0, &status) == 0 &&
          status.status == RDCU_CQ_CSTF_TXIM && !status.cbInQue && !status.cbOutQue,
          "closed status with a COMSTAT answers from the record as $STACOM does");
    check(!rdcu_comd_cevt(&d, (unsigned)-256, 0) &&
          rdcu_comd_cextfcn(&d, 0x183, 0) == INVALID &&
          rdcu_comd_ctx(&d, 0x1FF, 0) == (int)INVALID &&
          rdcu_comd_stacom(&d, 0xFFFFu, 0) == INVALID,
          "negative and invalid low-byte IDs remain invalid");
    check(rdcu_comd_cevt(&d, 0xFF00u, 0) == 0,
          "Win16 negative event ID does not alias closed COM1");
    check(rdcu_comd_cextfcn(&d, 0x8000u, 0) == INVALID,
          "Win16 negative escape ID does not alias closed COM1");
    check(rdcu_comd_ctx(&d, 0xFF00u, 0) == (int)INVALID,
          "Win16 negative immediate ID does not alias closed COM1");
    check(rdcu_comd_cevt(&d, 0x80, 0) == 0 &&
          rdcu_comd_cflush(&d, 0x80, 0) == (int)INVALID,
          "the closed UART shortcut excludes LPT1");
    d.host.win31 = 1;
    hw.usb = 0;
    check(rdcu_comd_cevt(&d, 0, 0) == events &&
          rdcu_comd_cflush(&d, 0, 0) == 0 && rdcu_comd_csetbrk(&d, 0) == 0 &&
          rdcu_comd_ctx(&d, 0, 1) == 0x4000 && rdcu_comd_enable(&d, 0, 0, 0, 0) == 1,
          "a closed USB mapping of COM1 answers from the same COM1 record");
    hw.usb = 5;
    d.host.win31 = 0;
    check(rdcu_comd_reccom(&d, 0x100) == -1 &&
          rdcu_comd_trmcom(&d, 0x100) == (int)INVALID,
          "byte I/O and close keep their wide-ID rules");
    check(hw.io == io, "stale calls never touch UART hardware");
    check(rdcu_comd_ctx(&d, 1, 0x56) == 0, "closed immediate slots are per-port");
    check(queues(0, 8) == 0, "setque succeeds on the closed UART");
    check(events && events->word == RDCU_CQ_EV_RXCHAR && events->modem == 0x30,
          "setque preserves the closed event word and modem status");
    check(rdcu_comd_cevtget(&d, 0x100, 0xFFFF) == RDCU_CQ_EV_RXCHAR && events &&
          !events->word && !rdcu_comd_cevtget(&d, 0, 0xFFFF) && hw.io == io,
          "closed cevtget clears the requested bits of the resident word, as $EVTGET");
    hw.uart[0].msr = 0xB0;
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "reopen succeeds after setque");
    check(events && !events->word && events->modem == 0xB0,
          "reopen clears the event word and refreshes modem status");
    check(!d.uart[0].cq.txim && rdcu_comd_cevt(&d, 0, 0) == events,
          "reopen discards stale immediate output and keeps the event address");
    sent_count = hw.uart[0].tx_count;
    check(rdcu_comd_ctx(&d, 0x200, 'A') == 0 && hw.uart[0].tx_count == sent_count + 1 &&
          hw.uart[0].sent[sent_count] == 'A',
          "a wide immediate-send ID selects the live UART");
    receive(0, 'P', UR_LSR_PARITY);
    check(rdcu_comd_cextfcn(&d, 0x200, 8) == ERROR(RXPARITY) &&
          rdcu_comd_stacom(&d, 0x200, &status) == ERROR(RXPARITY) &&
          status.cbInQue == 1,
          "live wide-ID escape and status use the same UART");
    locked();
}

static void close_event_snapshot(void)
{
    struct uart *u = &hw.uart[0];
    struct rdcu_comd_events *events;

    fresh(RDCU_COMD_STANDARD);
    d.host.win31 = 0;
    open_port(0);
    events = rdcu_comd_cevt(&d, 0, 0xFFFF);
    u->tx_holding = 1;
    check(rdcu_comd_sndcom(&d, 0, 'T') == 0 && d.uart[0].cq.txcount == 1 &&
          !u->tx_count, "busy transmit register keeps the byte queued before close");
    (void)rdcu_comd_cevtget(&d, 0, 0xFFFF);
    check(events && !events->word, "clear the resident event word before close");
    hw.auto_tx = 1;
    check(rdcu_comd_trmcom(&d, 0) == 0 && u->tx_count == 1 && u->sent[0] == 'T',
          "close drains the queued byte");
    check(events && events->word == RDCU_CQ_EV_TXEMPTY,
          "closed event block retains TXEMPTY from the close drain");
    locked();
}

static void closed_win31_queries(void)
{
    static const unsigned long answers[] = {
        0x82, 3, BASEIRQ(0x2F8, 3), BASEIRQ(0x2F8, 3)
    };
    static const int escapes[] = { 0, 1, 2, 3, 4, 5, 6, 7, 12, -1 };
    unsigned id, i;
    int fcn, queue;

    for (id = 1; id <= 0x101; id += 0x100) {
        fresh(RDCU_COMD_STANDARD);
        open_port(1);
        check(rdcu_comd_trmcom(&d, 1) == 0, "close Windows 3.1 COM2 before escape queries");
        for (fcn = RDCU_COMD_GETMAXLPT; fcn <= 11; fcn++)
            check(rdcu_comd_cextfcn(&d, id, fcn) ==
                  answers[fcn - RDCU_COMD_GETMAXLPT],
                  "closed Windows 3.1 UART keeps escape queries on direct and aliased IDs");
        for (i = 0; i < sizeof escapes / sizeof escapes[0]; i++)
            check(rdcu_comd_cextfcn(&d, id, escapes[i]) == 0,
                  "closed Windows 3.1 UART returns zero for escapes outside 8 through 11");
        for (queue = 0; queue <= 1; queue++)
            check(rdcu_comd_cflush(&d, id, queue) == 0,
                  "closed Windows 3.1 UART returns zero for either flush");
        check(rdcu_comd_csetbrk(&d, id) == 0,
              "closed Windows 3.1 UART returns zero for set-break");
        check(rdcu_comd_cclrbrk(&d, id) == 0,
              "closed Windows 3.1 UART returns zero for clear-break");
        check(rdcu_comd_cevt(&d, id, 0xFFFF) == &d.uart[1].events,
              "closed Windows 3.1 UART returns the resident event block");
        check(rdcu_comd_stacom(&d, id, 0) == 0,
              "closed Windows 3.1 UART returns zero for null STACOM");
        check(rdcu_comd_ctx(&d, id, 'A') == 0,
              "closed Windows 3.1 UART accepts the first immediate byte");
        check(rdcu_comd_ctx(&d, id, 'B') == 0x4000,
              "closed Windows 3.1 UART reports a busy immediate slot");
        locked();
    }
}

struct usb_reply {
    unsigned op, status, shape, elapsed;
    unsigned short published, applied;
    unsigned char tx, rx, gates, work;
};

struct usb_movement {
    unsigned short taken, returned, core, inflight, ring;
    unsigned char flow, modem, line, deltas, parity, overrun, ri;
    unsigned char pairs[6];
};

#define USB_REPLY_AX 1
#define USB_REPLY_WRONG_TOKEN 2
#define USB_REPLY_BAD_LENGTH 3
#define USB_REPLY_BAD_STATUS 4
#define USB_REPLY_AX_PAYLOAD 5
#define USB_REPLY_TRUNCATED_IDENTITY 6
#define USB_REPLY_WRONG_GENERATION 7
#define USB_REPLY_LOST 8
#define USB_TEST_TOKEN 0x11223304UL

/* Simulate both interrupt paths against the DOS request and staging layout. */
static struct {
    unsigned id, version, installation_segment, stage, selector;
    unsigned calls, discoveries, ports, allocations, frees, fail_descriptor;
    unsigned descriptor_calls;
    unsigned status, request_status, reads, public_reads;
    unsigned installation_offset;
    int ax_only;
    unsigned char public_block[128];
    unsigned long base, limit, length;
    int bad_install, bad_stage, no_stage, call_failure, simulated, reenter;
    unsigned char *stage_memory;
    unsigned char block[4096], rows[128];
    const struct usb_reply *script;
    unsigned steps, next, releases, root;
    unsigned long ended, release_token;
    struct rdcu_comd_clock bios;
    int bios_time, tick_in_xfer, data_spans;
    struct rdcu_serxfer sent[24];
    struct usb_movement movement[24], task_movement[2][2];
    unsigned task_turns[2], turn_slot[24], per_port_replies;
    unsigned lease_arg[24], ready_step;
    unsigned hold_calls[4], cleanup_calls, early_takes, hold_limit;
    unsigned char held[4];
    unsigned long live[4], ended_slot[4], next_token[4];
    int slot_tokens;
    int guarded_script;
    unsigned watermark_on_take, frozen_release, nested_reactivate;
    unsigned close_status, close_transfers, close_case;
    unsigned long lifecycle_token;
    unsigned char offered[24][16];
    unsigned tx_before[24], rx_before[24];
    int track_events, commit_movement;
    unsigned char event_counter, last_event, event_mirror;
    unsigned committed;
    unsigned char committed_bytes[16];
} usb;

static unsigned long usb_read32(const unsigned char *p)
{
    return p[0] | ((unsigned long)p[1] << 8) |
           ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

static void usb_timer_check(const char *name)
{
    unsigned calls = usb.calls, reads = usb.reads, public_reads = usb.public_reads;
    unsigned descriptors = usb.descriptor_calls, selector = usb.selector;
    struct rdcu_comd_rm frame = d.usb.regs;
    unsigned char block[RDCU_SERXFER_STAGE_RESULT + RDCU_SERXFER_BYTES];
    unsigned flags;

    memcpy(block, usb.stage_memory, sizeof(block));
    flags = enter_host(0);
    rdcu_comd_tick(&d);
    leave_host(0, flags);
    check(usb.calls == calls && usb.reads == reads && usb.public_reads == public_reads &&
          usb.descriptor_calls == descriptors && usb.selector == selector &&
          !memcmp(&frame, &d.usb.regs, sizeof(frame)) &&
          !memcmp(block, usb.stage_memory, sizeof(block)), name);
}

static int usb_xfer_fixture(struct rdcu_comd_rm *r, unsigned char *req)
{
    static const struct usb_reply absent = {
        RDCU_SERXFER_OP_TAKE, RDCU_E_NODEV, 0, 0, 0, 0, 0, 0, 0, 0
    };
    const struct usb_reply *step = &absent;
    struct rdcu_serxfer *x = (struct rdcu_serxfer *)(req + RDCU_SERXFER_STAGE_RESULT);
    unsigned op = (unsigned)usb_read32(req + RDCU_REQ_ARG1);
    unsigned i, n = usb.next;
    unsigned slot = (unsigned)usb_read32(req + RDCU_REQ_ARG0);
    unsigned long live = usb.slot_tokens ? usb.live[slot] : USB_TEST_TOKEN;
    unsigned long ended = usb.slot_tokens ? usb.ended_slot[slot] : usb.ended;
    unsigned long release_token = live && live != usb.next_token[slot] ? live : ended;
    struct rdcu_comd_port *port = &d.uart[slot == 2];

    /* Close's synchronous drain is independent of the exchange script
       used by the scenario. Its dedicated cases account for each call. */
    if (port->open && port->closing && (op == RDCU_SERXFER_OP_STATUS || op == RDCU_SERXFER_OP_TRANSFER)) {
        check(d.usb.busy && port->open && port->cq.rx && port->cq.tx &&
              (hw.flags & 0x200), "close keeps the token and USER queues reserved during drain");
        check(x->token == port->usb_token && !x->rx_room,
              "close drain uses its live token without borrowing an RX span");
        r->ax = req[RDCU_REQ_STATUS] = RDCU_E_OK;
        req[RDCU_REQ_RETLEN] = RDCU_SERXFER_BYTES;
        x->out_token = x->token;
        x->generation = (unsigned char)x->token;
        x->present = 1;
        x->lifecycle = RDCU_SERXFER_LIFE_PRESENT;
        x->gates = RDCU_SERXFER_GATE_INITIAL_RELEASED;
        x->flow_state = RDCU_SERXFER_FLOW_BRIDGE_IDLE;
        x->modem = 0xb0;
        if (op == RDCU_SERXFER_OP_TRANSFER) {
            usb.close_transfers++;
            x->tx_taken = x->tx_count;
            if (usb.close_case == 4) {
                x->tx_taken = 0;
                hw.now = (hw.now + COMD_USB_OPEN_MS - COMD_USB_CALL_MS / 2) &
                         0xffffffffUL;
            }
            if (usb.close_case)
                check(x->tx_count == 1 && req[RDCU_SERXFER_STAGE_TX] == 'x',
                      "close offers the accepted USER byte");
        } else if (usb.close_case) {
            usb.close_status++;
            if (usb.close_status == 1)
                x->tx_ring = 1;
            if (usb.close_case == 3) {
                x->tx_core = 1;
                hw.now += 1000;
            } else if (usb.close_status == 2)
                x->flow_state = 0;
        }
        if (usb.close_case == 2) {
            x->modem &= ~0x10;
            if (op == RDCU_SERXFER_OP_STATUS)
                hw.now += 100;
        }
        return 1;
    }

    check((hw.flags & 0x200) && hw.enters == hw.leaves,
          "XFER runs with the queue lock released, including a refused call");
    check(r->es == usb.stage && !r->bx &&
          (usb_read32(req + RDCU_REQ_ARG0) == 3 ||
           (d.host.task_open && usb_read32(req + RDCU_REQ_ARG0) == 2)) &&
          (op == RDCU_SERXFER_OP_LEASE ? usb_read32(req + RDCU_REQ_ARG2) <= 1 :
           !usb_read32(req + RDCU_REQ_ARG2)) &&
          usb_read32(req + RDCU_REQ_BUFLEN) == 96 &&
          usb_read32(req + RDCU_REQ_BUF) == ((unsigned long)usb.stage << 16 | 0x20) &&
          !usb_read32(req + RDCU_REQ_RETLEN) && !usb_read32(req + RDCU_REQ_RSV),
          "XFER uses the slot index and exact staging frame");
    /* Give unexpected calls their own reply without advancing the script. */
    if (usb.guarded_script && op == RDCU_SERXFER_OP_TAKE && x->token &&
        n < usb.steps && usb.script[n].op != op) {
        usb.early_takes++;
        r->ax = RDCU_E_BUSY;
        return 1;
    }
    if (op == RDCU_SERXFER_OP_LEASE && !usb_read32(req + RDCU_REQ_ARG2)) {
        usb.hold_calls[slot]++;
        if (slot == 2 && usb.hold_limit && usb.hold_calls[slot] > usb.hold_limit) {
            r->ax = RDCU_E_BUSY;
            return 1;
        }
    }
    if (usb.guarded_script && op == RDCU_SERXFER_OP_LEASE &&
        n < usb.steps && usb.script[n].op != op) {
        r->ax = RDCU_E_BUSY;
        return 1;
    }
    if (usb.guarded_script && op == RDCU_SERXFER_OP_RELEASE &&
        n < usb.steps && usb.script[n].op != op) {
        usb.releases++;
        r->ax = RDCU_E_BUSY;
        return 1;
    }
    if (op == RDCU_SERXFER_OP_RELEASE && !d.uart[0].open && d.uart[0].closing) {
        usb.cleanup_calls++;
        if (usb.frozen_release && usb.cleanup_calls <= usb.frozen_release) {
            r->ax = RDCU_E_BUSY;
            return 1;
        }
        if (usb.guarded_script && n >= usb.steps) {
            r->ax = RDCU_E_BUSY;
            return 1;
        }
    }
    usb.next++;
    if (n < sizeof(usb.sent) / sizeof(usb.sent[0])) {
        usb.sent[n] = *x;
        usb.turn_slot[n] = slot;
        usb.lease_arg[n] = (unsigned)usb_read32(req + RDCU_REQ_ARG2);
    }
    for (i = RDCU_SERXFER_OUT_TOKEN; i < RDCU_SERXFER_BYTES; i++)
        if (((unsigned char *)x)[i])
            break;
    check(i == RDCU_SERXFER_BYTES, "XFER clears the output fields");
    check((x->tx_count ? x->tx_seg == usb.stage && x->tx_off == RDCU_SERXFER_STAGE_TX :
                       !x->tx_seg && !x->tx_off) &&
          (x->rx_room ? x->rx_seg == usb.stage && x->rx_off == RDCU_SERXFER_STAGE_RX :
                        !x->rx_seg && !x->rx_off), "XFER uses the exact movement spans");
    if (!usb.data_spans)
        check(!x->tx_count && !x->rx_room && !x->tx_seg && !x->tx_off &&
              !x->rx_seg && !x->rx_off, "USB control exchanges carry no movement spans");
    if (op == RDCU_SERXFER_OP_STATUS) {
        struct rdcu_serxfer query;

        memset(&query, 0, sizeof(query));
        query.token = usb.slot_tokens && port->usb_ended ? ended : live;
        check(!memcmp(x, &query, sizeof(query)), "STATUS sends only the token");
    }
    if (n < 24) {
        unsigned count = x->tx_count < 16 ? x->tx_count : 16;

        memcpy(usb.offered[n], req + RDCU_SERXFER_STAGE_TX, count);
        usb.tx_before[n] = d.uart[0].cq.txcount;
        usb.rx_before[n] = d.uart[0].cq.rxcount;
    }
    if (usb.slot_tokens && op == RDCU_SERXFER_OP_TRANSFER)
        check(live && x->token == live, "transfer uses its slot's live token");
    if (op == RDCU_SERXFER_OP_LEASE) {
        struct rdcu_serxfer lease;

        memset(&lease, 0, sizeof(lease));
        lease.token = live;
        check(!memcmp(x, &lease, sizeof(lease)), "lease sends only the live token");
    }
    if (op == RDCU_SERXFER_OP_TAKE) {
        if (ended)
            check(x->token == ended && x->flags == RDCU_SERXFER_F_RETAKE &&
                  x->root_psp == usb.root, "conditional take supplies the root and ended token");
        else
            check(!x->token && x->root_psp == usb.root,
                  "fresh take supplies the Windows root PSP");
    }
    if (op == RDCU_SERXFER_OP_RELEASE) {
        struct rdcu_serxfer release;
        memset(&release, 0, sizeof(release));
        release.token = usb.slot_tokens ? release_token :
                        usb.release_token ? usb.release_token : USB_TEST_TOKEN;
        release.flags = RDCU_SERXFER_F_RING_ONLY;
        usb.releases++;
        check(!memcmp(x, &release, sizeof(release)), "cleanup sends only token and ring-only flag");
    }
    if (usb.script) {
        check(n < usb.steps, "XFER stops at the scripted boundary");
        if (n < usb.steps)
            step = &usb.script[n];
    }
    check(op == step->op, "XFER operation follows the script");
    if (usb.nested_reactivate && op == RDCU_SERXFER_OP_LEASE &&
        usb.lease_arg[n] == RDCU_SERXFER_LEASE_HOLD) {
        usb.nested_reactivate = 0;
        check(!rdcu_comd_reactivate(&d) && d.suspended && d.usb.busy &&
              !d.uart[0].usb_held && hw.flags == COMD_IF,
              "reactivate inside HOLD refuses and preserves IF and the pending lease");
    }
    if (hw.task_probe == 4) {
        hw.task_probe = 5;
        task_timer(); /* inside the transfer, before commit */
    }
    if (usb.tick_in_xfer) {
        usb.tick_in_xfer = 0;
        check(d.usb.busy && d.uart[0].open, "timer enters during a live reserved XFER");
        usb_timer_check("timer leaves the reserved USB transport, frame and selector alone");
    }
    if (usb.bios_time) {
        unsigned long tick = usb.bios.tick + step->elapsed;

        if (tick >= 0x1800B0UL)
            tick -= 0x1800B0UL;
        hw.now = rdcu_comd_clock_update(&usb.bios, tick);
    } else
        hw.now = (hw.now + step->elapsed) & 0xffffffffUL;
    r->ax = (unsigned short)step->status;
    if (step->shape == USB_REPLY_AX || step->shape == USB_REPLY_AX_PAYLOAD) {
        if (step->shape == USB_REPLY_AX_PAYLOAD)
            x->out_token = USB_TEST_TOKEN;
        return 1;
    }
    if (step->status == RDCU_E_OK && op == RDCU_SERXFER_OP_TAKE) {
        if (usb.watermark_on_take == 1)
            d.usb.settings.XonLim = 9;
        if (usb.watermark_on_take == 2)
            d.usb.settings.XoffLim = 9;
    }
    if (step->status == RDCU_E_OK && op == RDCU_SERXFER_OP_LEASE)
        usb.held[slot] = !usb_read32(req + RDCU_REQ_ARG2);
    if (step->shape == USB_REPLY_LOST)
        return 0;
    if (step->status == RDCU_E_OK && op == RDCU_SERXFER_OP_RELEASE &&
        (!usb.slot_tokens || x->token == live)) {
        usb.held[slot] = 0;
        usb.live[slot] = 0;
    }
    req[RDCU_REQ_STATUS] = (unsigned char)step->status;
    if (step->status == RDCU_E_BADARG)
        return 1;   /* The shell leaves RETLEN zero on a bad argument. */
    req[RDCU_REQ_RETLEN] = step->shape == USB_REPLY_BAD_LENGTH ||
                          step->shape == USB_REPLY_BAD_STATUS ? 95 : 96;
    if (step->shape == USB_REPLY_BAD_STATUS)
        req[RDCU_REQ_STATUS + 1] = 1;
    if (step->shape == USB_REPLY_TRUNCATED_IDENTITY)
        req[RDCU_REQ_RETLEN] = RDCU_SERXFER_LIFECYCLE;
    x->lifecycle = step->status == RDCU_E_AWAY ? RDCU_SERXFER_LIFE_AWAY :
                   step->status == RDCU_E_NODEV ? RDCU_SERXFER_LIFE_ABSENT :
                   RDCU_SERXFER_LIFE_PRESENT;
    x->present = x->lifecycle == RDCU_SERXFER_LIFE_PRESENT;
    x->generation = 4 + (step->shape == USB_REPLY_WRONG_GENERATION ||
                         (op == RDCU_SERXFER_OP_TAKE && step->shape == USB_REPLY_WRONG_TOKEN));
    if (step->status == RDCU_E_OK && op != RDCU_SERXFER_OP_RELEASE)
        x->out_token = USB_TEST_TOKEN + (step->shape == USB_REPLY_WRONG_TOKEN ? 0x100UL : 0);
    if (usb.slot_tokens) {
        if (op == RDCU_SERXFER_OP_TAKE && step->status == RDCU_E_OK) {
            live = usb.live[slot] = usb.next_token[slot];
            usb.next_token[slot] += 0x101UL;
        } else if (step->status == RDCU_E_AWAY && live) {
            usb.ended_slot[slot] = live;
            usb.live[slot] = 0;
        }
        if (x->out_token) {
            x->out_token = live;
            x->generation = (unsigned char)live;
        }
    }
    x->settings_published = step->published;
    x->settings_applied = step->applied;
    x->tx_purge_published = step->gates & 1 && op == 0 ? 0 : 255;
    x->rx_purge_published = step->gates & 2 && op == 0 ? 1 : 0;
    x->tx_purge_applied = step->tx;
    x->rx_purge_applied = step->rx;
    x->gates = step->gates;
    x->work = step->work;
    if (usb.ready_step && step->status == RDCU_E_AWAY) {
        x->present = 1;
        if (n >= usb.ready_step)
            x->work |= RDCU_SERXFER_WORK_READY;
    }
    if (usb.lifecycle_token && n > usb.ready_step && x->out_token)
        x->out_token = usb.lifecycle_token;
    if (n < 24) {
        const struct usb_movement *m = &usb.movement[n];

        if (usb.per_port_replies && op == RDCU_SERXFER_OP_TRANSFER && (slot == 2 || slot == 3)) {
            unsigned port = slot == 2;
            unsigned turn = usb.task_turns[port]++;

            if (turn < 2)
                m = &usb.task_movement[port][turn];
        }

        x->tx_taken = m->taken;
        x->rx_returned = m->returned;
        x->tx_core = m->core;
        x->tx_inflight = m->inflight;
        x->tx_ring = m->ring;
        x->flow_state = m->flow;
        x->modem = m->modem ? m->modem : 0xb0;
        x->line_events = m->line;
        x->modem_deltas = m->deltas;
        x->parity_event = m->parity;
        x->overrun = m->overrun;
        x->ri_end = m->ri;
        memcpy(req + RDCU_SERXFER_STAGE_RX, m->pairs, sizeof(m->pairs));
        if (usb.commit_movement && m->taken && m->taken <= usb.sent[n].tx_count) {
            usb.committed = m->taken;
            memcpy(usb.committed_bytes, usb.offered[n], m->taken);
        }
    }
    if (usb.track_events) {
        if (op == RDCU_SERXFER_OP_TAKE)
            usb.event_mirror = usb.event_counter;
        if (op == RDCU_SERXFER_OP_TRANSFER && x->ack_parity == usb.last_event)
            usb.event_mirror = x->ack_parity;
        if (n == 1)
            usb.event_counter++;
        if (op == RDCU_SERXFER_OP_TAKE || op == RDCU_SERXFER_OP_TRANSFER ||
            op == RDCU_SERXFER_OP_STATUS) {
            x->parity_event = usb.last_event = usb.event_counter;
            x->line_events = usb.event_counter != usb.event_mirror ? 2 : 0;
        }
    }
    return 1;
}

static int usb_interrupt(void *ctx, int simulated, struct rdcu_comd_rm *r)
{
    unsigned fn = r->ax & 255u;
    unsigned char *req = usb.stage_memory;
    unsigned i;

    (void)ctx;
    usb.calls++;
    check(simulated == usb.simulated && (hw.flags & 0x200),
          "USB interrupt uses the task-side direct or DPMI path");
    check(!r->di && !r->di_hi && !r->si && !r->si_hi && !r->bp &&
          !r->bp_hi && !r->reserved[0] && !r->reserved[1] &&
          !r->bx_hi && !r->dx && !r->dx_hi && !r->cx && !r->cx_hi &&
          !r->ax_hi && !r->flags && !r->ds && !r->fs && !r->gs &&
          !r->ip && !r->cs && !r->sp && !r->ss,
          "USB call starts with a clean real-mode frame");
    if ((r->ax >> 8) != usb.id)
        return 1;
    if (fn == RDCU_AL_CHECK || fn == RDCU_AL_SER_STAGE) {
        check(!r->bx && !r->es, "discovery clears input address and signature");
        if (fn == RDCU_AL_SER_STAGE) {
            usb.discoveries++;
            if (usb.no_stage)
                return 1;
        }
        r->ax = (usb.id << 8) | 255;
        r->bx = (fn ? usb.bad_stage : usb.bad_install) ? 0 : RDCU_MX_BX;
        r->cx = RDCU_MX_CX;
        r->dx = fn ? usb.stage : usb.version;
        r->es = usb.installation_segment;
        r->di = (unsigned short)usb.installation_offset;
        r->di_hi = r->si = r->si_hi = r->bp = r->bp_hi = 0x1234;
        r->reserved[0] = r->reserved[1] = 0x5678;
        r->bx_hi = r->dx_hi = r->cx_hi = r->ax_hi = 0x1234;
        r->flags = r->ds = r->fs = r->gs = r->ip = r->cs = r->sp = r->ss = 0x1234;
        return 1;
    }
    if (req[RDCU_REQ_FN] == RDCU_FN_SER_XFER)
        return usb_xfer_fixture(r, req);
    usb.ports++;
    if (usb.reenter) {
        usb.reenter = 0;
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) && usb.ports == 1 &&
              r->es == usb.stage, "nested open cannot reuse the in-flight frame");
    }
    check(fn == RDCU_AL_CALL && r->es == usb.stage && !r->bx,
          "PORTS uses the real-mode staging segment and exact request offset");
    check(req[0] == RDCU_FN_SER_PORTS && !req[1] &&
          usb_read32(req + RDCU_REQ_BUFLEN) == 128 &&
          usb_read32(req + RDCU_REQ_BUF) == ((unsigned long)usb.stage << 16 | 0x20),
          "PORTS uses the exact four-row result span");
    check(!usb_read32(req + RDCU_REQ_ARG0) && !usb_read32(req + RDCU_REQ_ARG1) &&
          !usb_read32(req + RDCU_REQ_ARG2) && !usb_read32(req + RDCU_REQ_RETLEN) &&
          !usb_read32(req + RDCU_REQ_RSV),
          "PORTS zeroes arguments, return length and reserved bytes");
    if (usb.call_failure)
        return 0;
    r->ax = usb.status;
    if (usb.ax_only)
        return 1;
    if (req == usb.block)
        memcpy(req + RDCU_SERXFER_STAGE_RESULT, usb.rows, sizeof(usb.rows));
    req[RDCU_REQ_STATUS] = (unsigned char)usb.request_status;
    req[RDCU_REQ_STATUS + 1] = (unsigned char)(usb.request_status >> 8);
    for (i = 0; i < 4; i++)
        req[RDCU_REQ_RETLEN + i] = (unsigned char)(usb.length >> (i * 8));
    return 1;
}

static unsigned usb_descriptor(void *ctx, unsigned fn, unsigned sel,
                               unsigned long value)
{
    (void)ctx;
    usb.descriptor_calls++;
    check(usb.simulated && (hw.flags & 0x200), "selector calls are standard-mode task-side work");
    if (fn == 2) {
        check(sel == usb.installation_segment && !value,
              "DPMI segment alias uses the installation segment");
        return 0x37;
    }
    if (fn == 0) {
        usb.allocations++;
        check(!sel && value == 1 && !usb.selector, "allocate one LDT descriptor");
        if (usb.fail_descriptor == 1)
            return 0;
        usb.selector = 0x4f;
        return usb.selector;
    }
    check(sel && sel == usb.selector, "descriptor operation uses the owned selector");
    switch (fn) {
    case 1:
        usb.frees++;
        usb.selector = 0;
        return 1;
    case 7:
        usb.base = value;
        return usb.fail_descriptor != 7;
    case 8:
        usb.limit = value;
        check(value == 0xfff, "selector limit is exactly 0FFFh");
        return usb.fail_descriptor != 8;
    }
    check(0, "unexpected descriptor function");
    return 0;
}

static unsigned char *usb_memory(void *ctx, unsigned address)
{
    (void)ctx;
    if (address == (usb.simulated ? 0x37u : usb.installation_segment)) {
        usb.public_reads++;
        return usb.public_block;
    }
    usb.reads++;
    check(address == (usb.simulated ? usb.selector : usb.stage),
          "memory uses the stage segment or owned selector at offset zero");
    return usb.stage_memory;
}

static void usb_setup(unsigned mode)
{
    fresh(mode);
    memset(&usb, 0, sizeof(usb));
    usb.id = 0xc1;
    usb.version = 12;
    usb.installation_segment = 0x81a0;
    usb.installation_offset = 0x10;
    memcpy(usb.public_block + 0x10, "RDCB", 4);
    usb.public_block[0x10 + RDCU_PB_VERSION] = RDCU_API_VERSION_12;
    usb.public_block[0x10 + RDCU_PB_SIZE] = RDCU_PB_BYTES;
    usb.public_block[0x10 + RDCU_PB_ID] = (unsigned char)usb.id;
    usb.stage = 0x91b0;
    usb.simulated = mode == RDCU_COMD_STANDARD;
    usb.length = 32;
    usb.stage_memory = usb.block;
    usb.rows[0] = 3;
    usb.rows[1] = 1;
    usb.block[0xa0] = 0xa5;
    d.host.usb_interrupt = usb_interrupt;
    d.host.usb_descriptor = usb_descriptor;
    d.host.usb_memory = usb_memory;
    usb.root = d.usb.root_psp = 0x1357;
}

static void usb_discovery(void)
{
    unsigned i;
    static const unsigned failures_at[] = { 1, 7, 8 };

    usb_setup(RDCU_COMD_REAL);
    usb.bad_install = 1;
    check(comd_usb_refresh(&d, 0) == COMD_USB_UNAVAILABLE && !usb.discoveries,
          "installation signature must match");
    usb.bad_install = 0;
    usb.public_block[0x10 + RDCU_PB_VERSION] = 8;
    usb.version = 8;
    check(comd_usb_refresh(&d, 0) == COMD_USB_UNAVAILABLE && !usb.discoveries,
          "API 0.8 cannot discover staging");
    usb.public_block[0x10 + RDCU_PB_VERSION] = 11;
    usb.version = 11;
    check(comd_usb_refresh(&d, 0) == COMD_USB_UNAVAILABLE && !usb.discoveries,
          "API 0.11 cannot discover staging");
    usb.public_block[0x10 + RDCU_PB_VERSION] = 12;
    usb.public_block[0x10 + RDCU_PB_VERSION + 1] = 1;
    usb.version = 0x10c;
    check(comd_usb_refresh(&d, 0) == COMD_USB_UNAVAILABLE && !usb.discoveries,
          "different API major cannot discover staging");
    usb.public_block[0x10 + RDCU_PB_VERSION + 1] = 0;
    usb.version = 12;
    usb.stage = 0;
    check(comd_usb_refresh(&d, 0) == COMD_USB_UNAVAILABLE && !usb.ports,
          "zero staging segment prevents PORTS");
    usb.stage = 0x91b0;
    usb.no_stage = 1;
    check(comd_usb_refresh(&d, 0) == COMD_USB_UNAVAILABLE && !usb.ports,
          "missing staging discovery prevents PORTS");
    usb.no_stage = 0;
    usb.bad_stage = 1;
    check(comd_usb_refresh(&d, 0) == COMD_USB_UNAVAILABLE && !usb.ports,
          "staging signature must match");
    usb.bad_stage = 0;
    check(comd_usb_refresh(&d, 0) == 3 && usb.ports == 1 && !usb.allocations &&
          usb.block[0xa0] == 0xa5,
          "assigned empty COM1 uses the row index for USB");
    usb.length = 0;
    check(comd_usb_refresh(&d, 0) == COMD_USB_EMPTY, "PORTS allows an empty list");
    usb.length = 32;
    check(comd_usb_refresh(&d, 1) == COMD_USB_NO_MATCH,
          "PORTS distinguishes a validated list with no matching COM");
    usb.length = 128;
    for (i = 0; i < 3; i++) {
        usb.rows[0x20 + i * 32] = (unsigned char)i;
        usb.rows[0x21 + i * 32] = (unsigned char)(i + 2);
    }
    check(comd_usb_refresh(&d, 3) == 2 && usb.block[0xa0] == 0xa5,
          "PORTS accepts the fourth row within the result span");
    usb.stage = 0xff00;
    check(comd_usb_refresh(&d, 3) == 2, "staging can end exactly at 1 MiB");
    usb.stage++;
    check(comd_usb_refresh(&d, 3) == COMD_USB_UNAVAILABLE, "staging cannot extend above 1 MiB");
    usb.stage = 0x91b0;
    usb.length = 160;
    check(comd_usb_row_count(usb.length) == -1,
          "PORTS row count is bounded");
    usb.length = 0x10020UL;
    check(comd_usb_refresh(&d, 0) == COMD_USB_INVALID, "PORTS length is checked before narrowing");
    usb.length = 33;
    check(comd_usb_refresh(&d, 0) == COMD_USB_INVALID, "PORTS rows must be aligned");
    usb.length = 32;
    usb.rows[0] = 4;
    check(comd_usb_refresh(&d, 0) == COMD_USB_INVALID, "PORTS rejects an invalid index");
    usb.rows[0] = 3;
    usb.length = 64;
    usb.rows[0x20] = 0;
    usb.rows[0x21] = 1;
    check(comd_usb_refresh(&d, 0) == COMD_USB_INVALID, "PORTS rejects duplicate COM numbers");
    usb.rows[0x20] = 3;
    usb.rows[0x21] = 2;
    check(comd_usb_refresh(&d, 0) == COMD_USB_INVALID, "PORTS rejects duplicate indices");
    usb.length = 32;
    usb.ax_only = 1;
    usb.status = RDCU_E_AWAY;
    check(comd_usb_refresh(&d, 0) == COMD_USB_AWAY, "PORTS reports AX-only AWAY");
    usb.status = RDCU_E_NODEV;
    check(comd_usb_refresh(&d, 0) == COMD_USB_NODEV, "PORTS reports AX-only NODEV");
    usb.status = RDCU_E_BUSY;
    check(comd_usb_refresh(&d, 0) == COMD_USB_BUSY, "PORTS reports AX-only BUSY");
    usb.status = RDCU_E_NOCORE;
    check(comd_usb_refresh(&d, 0) == COMD_USB_REFUSED, "PORTS reports other refusals");
    usb.ax_only = 0;
    usb.status = 0;
    usb.request_status = RDCU_E_AWAY;
    check(comd_usb_refresh(&d, 0) == COMD_USB_INVALID, "PORTS rejects request status failure");
    usb.request_status = 0x0100;
    check(comd_usb_refresh(&d, 0) == COMD_USB_INVALID, "PORTS rejects high-byte-only request status");
    usb.request_status = 0;
    usb.call_failure = 1;
    check(comd_usb_refresh(&d, 0) == COMD_USB_REFUSED, "PORTS rejects a failed interrupt call");

    for (i = 0; i < sizeof(failures_at) / sizeof(failures_at[0]); i++) {
        usb_setup(RDCU_COMD_STANDARD);
        usb.fail_descriptor = failures_at[i];
        check(comd_usb_refresh(&d, 0) == COMD_USB_UNAVAILABLE && !usb.ports && !usb.selector &&
              usb.frees == (i != 0), "descriptor failure leaves no mapping");
    }
    usb_setup(RDCU_COMD_STANDARD);
    check(comd_usb_refresh(&d, 0) == 3 && usb.base == 0x91b00UL && usb.limit == 0xfff,
          "standard-mode mapping uses the staging paragraph");
    check(comd_usb_refresh(&d, 0) == 3 && usb.allocations == 1 &&
          usb.ports == 2 && usb.discoveries == 2, "open rechecks and refreshes a cached mapping");
    usb.installation_segment++;
    check(comd_usb_refresh(&d, 0) == 3 && usb.allocations == 2 && usb.frees == 1,
          "installation change invalidates the cached mapping");
    usb.stage++;
    usb.rows[1] = 2;
    check(comd_usb_refresh(&d, 1) == 3 && usb.allocations == 3 && usb.frees == 2 &&
          usb.base == 0x91b10UL, "changed staging segment and assignment are refreshed");
    usb.stage = 0;
    check(comd_usb_refresh(&d, 1) == COMD_USB_UNAVAILABLE && !usb.selector && usb.frees == 3,
          "lost staging invalidates the cached mapping");

    usb_setup(RDCU_COMD_STANDARD);
    check(queues(0, 8) == 0, "USB precedence has valid USER queues");
    usb.reenter = 1;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) && usb.ports == 1 &&
          usb.allocations == 1 && usb.frees == 1 && !usb.selector,
          "failed first USB open frees its selector");
    check(!hw.io && !hw.installs[4], "assigned empty USB leaves the UART untouched");
    usb.status = RDCU_E_BUSY;
    usb.ax_only = 1;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
          !hw.io && !hw.installs[4], "AX-only BUSY retains the known USB assignment");
    usb.status = 0;
    usb.ax_only = 0;
    check(comd_usb_refresh(&d, 0) == 3, "retain a task-side mapping for teardown");
    rdcu_comd_shutdown(&d, 0);
    check(!usb.selector && usb.frees == 3, "WEP frees the retained selector");
    rdcu_comd_shutdown(&d, 0);
    check(usb.frees == 3, "WEP teardown does not free a second time");

    usb_setup(RDCU_COMD_ENHANCED);
    open_port(0);
    check(d.uart[0].open && hw.installs[4] == 1 && !usb.calls && !usb.allocations,
          "enhanced open uses the UART without USB discovery");

    usb_setup(RDCU_COMD_STANDARD);
    usb.length = 0;
    open_port(0);
    check(d.uart[0].open && hw.io && hw.installs[4] == 1 && usb.ports == 1,
          "a valid empty PORTS list permits UART open");

    usb_setup(RDCU_COMD_STANDARD);
    usb.status = RDCU_E_BUSY;
    usb.ax_only = 1;
    open_port(0);
    check(d.uart[0].open && hw.installs[4] == 1 && usb.ports == 1,
          "AX-only BUSY permits a UART never seen as USB");

    usb_setup(RDCU_COMD_STANDARD);
    usb.public_block[0x10 + RDCU_PB_STATE] = RDCU_ST_WINDOWS;
    check(comd_usb_refresh(&d, 0) == COMD_USB_STOPPED && usb.public_reads == 1 &&
          !usb.allocations && !usb.reads && !usb.ports,
          "stopped installation cannot access staging");

    usb_setup(RDCU_COMD_REAL);
    usb.public_block[0x10 + RDCU_PB_SIG] = 'X';
    check(comd_usb_refresh(&d, 0) < 0 && usb.public_reads == 1 && !usb.reads && !usb.ports,
          "public block signature must match");

    usb_setup(RDCU_COMD_REAL);
    usb.public_block[0x10 + RDCU_PB_VERSION]--;
    check(comd_usb_refresh(&d, 0) < 0 && usb.public_reads == 1 && !usb.reads && !usb.ports,
          "public block version must match the installation reply");

    usb_setup(RDCU_COMD_REAL);
    usb.installation_offset = 0xfffc;
    check(comd_usb_refresh(&d, 0) < 0 && !usb.public_reads && !usb.reads && !usb.ports,
          "public block inspection cannot cross the segment end");
}

#define TAKE {1, 0, 0, 0, 65535, 65534, 254, 255, 3, 0}
#define STAGE {0, 0, 0, 0, 0, 65535, 254, 255, 0, 4}
#define RELEASE {2, 0, 0, 0, 0, 0, 0, 0, 0, 0}
#define OPEN_ACK {0, 0, 0, 0, 0, 0, 255, 0, 4, 0}
#define CONTROL_STAGE(count) {0, 0, 0, 0, count, (count) - 1, 255, 0, 4, 4}
#define CONTROL_ACK(count) {0, 0, 0, 0, count, count, 255, 0, 4, 0}

static void usb_script(unsigned mode, const struct usb_reply *script, unsigned n)
{
    usb_setup(mode);
    usb.script = script;
    hw.clock_step = 0;
    usb.steps = n;
    check(queues(0, 8) == 0, "USB setup uses USER queues before discovery");
    dcb.BaudRate = 0xff17;
    dcb.ByteSize = 5;
    dcb.Parity = 3;
    dcb.StopBits = 1;
    dcb.RlsTimeout = 23;
    dcb.fOutX = dcb.fOutxDsrFlow = dcb.fDtrflow = 1;
    dcb.XonChar = 'a';
    dcb.XoffChar = 'b';
    dcb.XonLim = 2;
    dcb.XoffLim = 3;
}

static void usb_enable_slot_tokens(void)
{
    usb.slot_tokens = 1;
    usb.live[3] = d.uart[0].usb_token;
    usb.next_token[3] = usb.live[3] ? usb.live[3] + 0x101UL : USB_TEST_TOKEN;
    usb.next_token[2] = USB_TEST_TOKEN + 0x210UL;
    usb.rows[32 + RDCU_SERPORT_INDEX] = 2;
    usb.rows[32 + RDCU_SERPORT_COM] = 2;
    usb.length = 64;
}

static void usb_open_session(void)
{
    static const struct usb_reply success[] = {
        TAKE, STAGE,
        {0, 0, 0, 100, 0, 65535, 255, 0, 4, 0},
        {0, 0, 0, 100, 0, 0, 254, 0, 4, 0},
        {0, 0, 0, 100, 0, 0, 255, 255, 4, 0},
        {0, 0, 0, 100, 0, 0, 255, 0, 0, 0},
        {0, 0, 0, 100, 0, 0, 255, 0, 4, 0},
        RELEASE
    };
    static const struct usb_reply expired[] = {
        TAKE, STAGE,
        {0, 0, 0, 1999, 0, 65535, 254, 255, 0, 0},
        {0, 0, 0, 1, 0, 0, 255, 0, 4, 0},
        RELEASE
    };
    static const struct usb_reply refused[] = {
        TAKE, STAGE, {0, 5, 1, 0, 0, 0, 0, 0, 0, 0},
        {2, 5, 1, 0, 0, 0, 0, 0, 0, 0},
        {2, 5, 1, COMD_USB_OPEN_MS - COMD_USB_CALL_MS, 0, 0, 0, 0, 0, 0},
        RELEASE
    };
    static const struct usb_reply terminal[][4] = {
        {TAKE, STAGE, {0, 7, 0, 0, 0, 0, 0, 0, 0, 0}, {2, 7, 0, 0, 0, 0, 0, 0, 0, 0}},
        {TAKE, STAGE, {0, 2, 0, 0, 0, 0, 0, 0, 0, 0}, {2, 2, 0, 0, 0, 0, 0, 0, 0, 0}},
        {TAKE, STAGE, {0, 5, 0, 0, 0, 0, 0, 0, 0, 32}, {2, 5, 0, 0, 0, 0, 0, 0, 0, 32}},
        {TAKE, STAGE, {0, 0, 0, 0, 0, 0, 255, 0, 12, 0}, RELEASE},
        {TAKE, STAGE, {0, 0, 2, 0, 0, 0, 255, 0, 4, 0}, RELEASE},
        {TAKE, STAGE, {0, 0, 3, 0, 0, 0, 255, 0, 4, 0}, RELEASE}
    };
    unsigned mode, i;
    int result;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        usb_script(mode, success, sizeof(success) / sizeof(success[0]));
        result = rdcu_comd_inicom(&d, 0, &dcb);
        check(result == 0 && usb.next == 7, "open waits for settings, both purges and both gates");
        check(usb.sent[1].settings_count == 0 && d.uart[0].usb_count == 0, "caller settings count wraps modulo 65536");
        check(usb.sent[1].baud == 14400 && usb.sent[1].data_bits == 5 &&
              usb.sent[1].parity == 3 && usb.sent[1].stop_code == 1 &&
              usb.sent[1].parity_check == 1 && usb.sent[1].flow == 0x59 &&
              usb.sent[1].xon == 'a' && usb.sent[1].xoff == 'b' &&
              usb.sent[1].xon_lim == 2 && usb.sent[1].xoff_lim == 3 &&
              usb.sent[1].user_rx_capacity == 8 && usb.sent[1].user_rx_free == 8 &&
              usb.sent[1].flags == 0x32, "USB DCB fields map to the wire");
        check(rdcu_comd_cextfcn(&d, 0, RDCU_COMD_GETBASEIRQ) == 0,
              "USB GETBASEIRQ stays zero");
        check(rdcu_comd_trmcom(&d, 0) == 0 && usb.releases == 1 && !usb.selector,
              "close releases the token and final selector");
        locked();

        usb_script(mode, expired, sizeof(expired) / sizeof(expired[0]));
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
              usb.next == 5 && usb.releases == 1, "open expires at two seconds");
        locked();

        usb_script(mode, refused, sizeof(refused) / sizeof(refused[0]));
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
              usb.next == 5 && usb.releases == 2,
              "AX-only BUSY fails open and uses token-only cleanup");
        check(rdcu_comd_sndcom(&d, 0, 'x') == (int)RDCU_COMD_INVALID &&
              (!usb.simulated || usb.selector), "unanswered release retains a token without an open USER queue");
        rdcu_comd_shutdown(&d, 0);
        check(usb.releases == 3 && !usb.selector, "shutdown attempts retained token cleanup");
        locked();

        for (i = 0; i < sizeof(terminal) / sizeof(terminal[0]); i++) {
            usb_script(mode, terminal[i], 4);
            check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
                  usb.next == 4 && usb.releases == 1,
                  "failed open releases its acquired token");
            check(!usb.selector && !hw.io, "terminal cleanup frees the mapping without touching a UART");
            locked();
        }
    }
}

static void usb_open_validation(void)
{
    unsigned mode, flags, calls;
    struct rdcu_comd_queues invalid = {0, 8, 0, 8};

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        usb_setup(mode);
        check(rdcu_comd_setque(&d, 0, &invalid) == IE(MEMORY) &&
              rdcu_comd_inicom(&d, 0, &dcb) == IE(MEMORY) &&
              !usb.next && !usb.selector, "invalid USER queues prevent TAKE");
        check(queues(0, 8) == 0, "validation has valid replacement queues");
        dcb.Parity = 5;
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(DEFAULT) &&
              !usb.next && !usb.selector && !d.uart[0].cq.rx && !d.uart[0].cq.tx,
              "invalid DCB prevents TAKE and detaches both USER queues");
        dcb.Parity = 0;
        check(queues(0, 8) == 0, "install new queues after the invalid DCB");
        d.usb.root_psp = 0;
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
              !usb.next && !usb.selector, "missing root PSP prevents TAKE");
        d.usb.root_psp = usb.root;
        calls = usb.calls;
        flags = enter_host(0);
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
              usb.calls == calls && !hw.flags,
              "excluded entry cannot call the USB transport");
        leave_host(0, flags);
        locked();
    }
}

static void usb_control_session(void)
{
    static const struct usb_reply controls[] = {
        TAKE, STAGE, OPEN_ACK,
        CONTROL_STAGE(1), CONTROL_ACK(1),
        CONTROL_STAGE(2), CONTROL_ACK(2),
        CONTROL_STAGE(3), CONTROL_ACK(3),
        CONTROL_STAGE(4), CONTROL_ACK(4),
        CONTROL_STAGE(5), CONTROL_ACK(5),
        {0, 0, 0, 0, 5, 5, 255, 0, 5, 0},
        {0, 0, 0, 0, 5, 5, 0, 0, 4, 0},
        {0, 0, 0, 0, 5, 5, 0, 0, 6, 0},
        {0, 0, 0, 0, 5, 5, 0, 1, 4, 0},
        {2, 5, 1, 0, 0, 0, 0, 0, 0, 0},
        {2, 5, 1, 0, 0, 0, 0, 0, 0, 0},
        RELEASE
    };
    static const struct usb_reply replay[] = {
        TAKE, STAGE, {0, 0, 0, 0, 0, 0, 255, 0, 4, 0}, RELEASE
    };
    unsigned mode, flags;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        usb_script(mode, controls, sizeof(controls) / sizeof(controls[0]));
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open before USB controls");
        usb_timer_check("timer leaves the live USB transport, frame and selector alone");
        usb.tick_in_xfer = 1;
        usb.movement[8].flow = RDCU_SERXFER_FLOW_MANUAL_HOLD;
        check(rdcu_comd_csetbrk(&d, 0) == 0 && usb.next == 5 &&
              usb.sent[3].flags == 64 && usb.sent[4].flags == 64 &&
              d.uart[0].cq.brk, "set break waits for application with the break bit set");
        dcb.BaudRate = 38400;
        dcb.fOutX = dcb.fOutxDsrFlow = dcb.fDtrflow = 0;
        dcb.RlsTimeout = 0;
        dcb.fInX = dcb.fOutxCtsFlow = dcb.fRtsflow = 1;
        dcb.fDtrDisable = 1;
        dcb.fParity = 0;
        check(rdcu_comd_setcom(&d, 0, &dcb) == 0 && usb.next == 7 &&
              usb.sent[5].baud == 38400 && usb.sent[5].flow == 0x26 &&
              usb.sent[5].flags == 0x62 && !usb.sent[5].parity_check &&
              usb.sent[5].settings_count == 1 && usb.sent[6].flags == 64 &&
              !usb.sent[6].baud && !usb.sent[6].manual && !usb.sent[6].settings_count,
              "SETCOM waits for application without restaging and keeps break");
        check(rdcu_comd_cextfcn(&d, 0, RDCU_CQ_SETXOFF) == 0 && usb.next == 9 &&
              usb.sent[7].manual == 1 && !usb.sent[7].baud &&
              usb.sent[7].settings_count == 2 && usb.sent[8].flags == 64 &&
              !usb.sent[8].manual && !usb.sent[8].settings_count &&
              (d.uart[0].cq.xoff_held & RDCU_CQ_HELD_APP),
              "SETXOFF waits for application without restaging and keeps break");
        check(rdcu_comd_cextfcn(&d, 0, RDCU_CQ_SETDTR) == 0 && usb.next == 11 &&
              usb.sent[9].manual == 5 && usb.sent[10].flags == 64 &&
              !usb.sent[10].manual && d.uart[0].cq.dtr,
              "SETDTR waits for application without restaging and keeps break");
        check(rdcu_comd_cclrbrk(&d, 0) == 0 && usb.next == 13 &&
              !usb.sent[11].flags && !usb.sent[12].flags && !d.uart[0].cq.brk,
              "clear break waits for application with the break bit clear");
        check(rdcu_cq_tx(&d.uart[0].cq, 'x') == 0 && rdcu_cq_ctx(&d.uart[0].cq, 'i') == 0 &&
              rdcu_comd_cflush(&d, 0, 0) == 0 && usb.next == 15 &&
              usb.sent[13].flags == 4 && !usb.sent[14].flags &&
              !d.uart[0].cq.txcount && d.uart[0].cq.txim && d.uart[0].cq.tximc == 'i',
              "TX flush waits for its accepted wraparound purge and keeps the immediate byte");
        check(rdcu_comd_cflush(&d, 0, 1) == 0 && usb.next == 17 &&
              usb.sent[15].flags == 8 && !usb.sent[16].flags,
              "RX flush waits for its own applied purge");
        check(rdcu_comd_trmcom(&d, 0) == RDCU_COMD_CLOSE_TIMEOUT &&
              usb.releases == 2 && !d.uart[0].cq.rx && !d.uart[0].cq.tx,
              "refused close drops USER queues but retains cleanup");
        check(rdcu_comd_trmcom(&d, 0) == 0 && usb.releases == 3 && !usb.selector,
              "close retry releases without USER storage");
        locked();

        usb_script(mode, replay, sizeof(replay) / sizeof(replay[0]));
        check(comd_usb_refresh(&d, 0) == 3, "map conditional take fixture");
        d.uart[0].usb_slot = 3;
        d.uart[0].cq.dtr = 1;
        d.uart[0].cq.rts = 0;
        d.uart[0].cq.brk = 1;
        usb.ended = 0x11223303UL;
        flags = comd_enter(&d);
        check(usb_reserve(&d, flags), "reserve the conditional take frame");
        comd_leave(&d, flags);
        check(usb_initialize(&d, &d.uart[0], &dcb, hw.now, usb.ended) &&
              (usb.sent[1].flags & ~RDCU_SERXFER_F_BREAK) ==
                  (RDCU_SERXFER_F_REPLAY | RDCU_SERXFER_F_SETTINGS | RDCU_SERXFER_F_DTR) &&
              usb.sent[1].baud == 14400 && usb.sent[1].xon_lim == 2,
              "saved replay carries the line and modem without advancing RATE");
        check(!(usb.sent[1].flags & RDCU_SERXFER_F_BREAK), "re-take does not replay break");
        check(usb_release(&d, &d.uart[0]) && usb.releases == 1,
              "release the conditionally acquired token");
        flags = comd_enter(&d);
        d.usb.busy = 0;
        comd_leave(&d, flags);
        rdcu_comd_shutdown(&d, 0);
        locked();
    }
}

static void usb_data_session(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK,
        OPEN_ACK, OPEN_ACK, OPEN_ACK,
        {3, 0, 0, 0, 0, 0, 255, 0, 4, 0},
        {3, 0, 0, 0, 0, 0, 255, 0, 4, 0},
        OPEN_ACK, {0, 5, USB_REPLY_AX, 0, 0, 0, 0, 0, 0, 0},
        {0, 5, 0, 0, 0, 0, 0, 0, 0, RDCU_SERXFER_WORK_MISMATCH}
    };
    struct rdcu_cq *q = &d.uart[0].cq;
    struct rdcu_cq_comstat status;
    unsigned mode, error, fill;
    char bytes[8];

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        usb_script(mode, steps, sizeof(steps) / sizeof(steps[0]));
        dcb.ByteSize = 8;
        dcb.StopBits = 0;
        dcb.fNull = dcb.fParity = dcb.fPeChar = 1;
        dcb.PeChar = '?';
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open before USB data movement");
        usb.data_spans = 1;
        rdcu_comd_cevt(&d, 0, 0xffff);
        q->txget = q->txput = q->txsize - 1;
        rdcu_cq_tx(q, 'A');
        rdcu_cq_tx(q, 'B');
        rdcu_cq_ctx(q, 'I');

        check(rdcu_comd_write(&d, 0, "CD", 2) == 2 && usb.next == 4 &&
              usb.sent[3].tx_count == 5 && !memcmp(usb.offered[3], "IABCD", 5) &&
              q->txim && q->txcount == 4 && !(q->err & ERROR(TXFULL)),
              "zero acceptance retains the priority byte and queues the new bytes");
        usb.movement[4].taken = 2;
        usb.movement[4].returned = 3;
        usb.movement[4].pairs[0] = 'a';
        usb.movement[4].pairs[1] = 2;
        usb.movement[4].pairs[2] = 'b';
        usb.movement[4].pairs[3] = 0x82;
        check(rdcu_comd_write(&d, 0, "EF", 2) == 2 && usb.next == 5 &&
              usb.tx_before[4] == 4 && !usb.rx_before[4] &&
              usb.sent[4].tx_count == 7 && !memcmp(usb.offered[4], "IABCDEF", 7) &&
              !q->txim && q->txcount == 5 && q->txget == 0,
              "only returned TX counts commit after the unlocked call");
        check(q->rxcount == 2 && q->rx[0] == 'a' && q->rx[1] == '?' &&
              !(q->err & ERROR(RXPARITY)),
              "RX attribution replaces parity data without replaying the line event");

        usb.movement[5].taken = 2;
        usb.movement[5].flow = RDCU_SERXFER_FLOW_REMOTE_HOLD;
        check(rdcu_comd_write(&d, 0, "G", 1) == 1 && usb.next == 6 &&
              usb.sent[5].tx_count == 6 && !memcmp(usb.offered[5], "BCDEFG", 6) &&
              q->txcount == 4 && q->txget == 2 && q->xoff_held == RDCU_CQ_HELD_RX,
              "the next XFER starts after the accepted prefix");

        usb.movement[6].core = 65535u;
        usb.movement[6].inflight = 2;
        usb.movement[6].ring = 3;
        usb.movement[6].flow = RDCU_SERXFER_FLOW_REMOTE_HOLD |
            RDCU_SERXFER_FLOW_MANUAL_HOLD | RDCU_SERXFER_FLOW_XOFF_SENT |
            RDCU_SERXFER_FLOW_TX_HALTED;
        usb.movement[6].modem = 0x90;
        usb.movement[6].line = 3;
        usb.movement[6].overrun = 255;
        usb.movement[6].parity = 1;
        usb.movement[6].deltas = 4;
        usb.movement[6].ri = 1;
        usb.movement[7] = usb.movement[6];
        error = rdcu_comd_stacom(&d, 0, &status);
        check((error & (ERROR(OVERRUN) | ERROR(RXPARITY))) ==
              (ERROR(OVERRUN) | ERROR(RXPARITY)) && status.cbInQue == 2 &&
              status.cbOutQue == 8 && status.status == (RDCU_CQ_CSTF_DSRHOLD |
                RDCU_CQ_CSTF_XOFFHOLD | RDCU_CQ_CSTF_XOFFSENT) &&
              d.uart[0].events.modem == 0x94 && !usb.sent[6].ack_overrun &&
              !usb.sent[6].flags,
              "STATUS reports independent errors, modem, flow and disjoint wrapped counts");
        check(rdcu_comd_stacom(&d, 0, &status) == 0,
              "a STATUS reread cannot latch a cleared error twice");

        fill = q->rxsize - q->rxcount;
        while (fill--)
            rdcu_cq_rx(q, 'F', 0);
        usb.movement[8].line = 1;
        usb.movement[8].overrun = 0;
        check(rdcu_comd_write(&d, 0, "H", 1) == 1 && usb.next == 9 &&
              !usb.sent[8].rx_room && !usb.sent[8].user_rx_free &&
              !usb.sent[8].tx_count && q->txcount == 5 &&
              usb.sent[8].ack_overrun == 255 && usb.sent[8].ack_parity == 1 &&
              usb.sent[8].ack_ri_end == 1 && q->rxcount == q->rxsize &&
              (q->err & ERROR(OVERRUN)),
              "full RX still acknowledges events, and a held output offers nothing and queues");

        rdcu_cq_tx(q, 'Z');
        rdcu_cq_ctx(q, '!');
        check(rdcu_comd_write(&d, 0, "JK", 2) == 2 && usb.next == 10 &&
              usb.sent[9].tx_count == 9 && !memcmp(usb.offered[9], "!DEFGHZJK", 9) &&
              q->txcount == 8 && q->txim && !(q->err & ERROR(TXFULL)),
              "AX-only BUSY leaves the offered bytes in place and queues to the capacity");
        check(rdcu_comd_write(&d, 0, "D", 1) == 0 && usb.next == 11 &&
              d.uart[0].usb_ended && !q->txcount && !q->txim &&
              (q->err & ERROR(MODE)) && q->rxcount == q->rxsize,
              "a validated stale token retires TX and retains RX");
        check(rdcu_comd_read(&d, 0, bytes, sizeof(bytes)) == sizeof(bytes) &&
              bytes[0] == 'a' && bytes[1] == '?' && usb.next == 11,
              "an ended session returns retained USER RX");
        locked();
    }
}

static void usb_purge_channels(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK,
        {0, 0, 0, 0, 0, 0, 255, 0, 6, 0},
        {0, 0, 0, 0, 0, 0, 254, 0, 5, 0},
        {0, 0, 0, 0, 0, 0, 0, 0, 4, 0},
        {0, 0, 0, 0, 0, 0, 255, 0, 5, 0},
        {0, 0, 0, 0, 0, 0, 255, 255, 6, 0},
        {0, 0, 0, 0, 0, 0, 255, 1, 4, 0},
        RELEASE
    };
    struct rdcu_cq *q = &d.uart[0].cq;

    usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open before directional purge boundaries");
    rdcu_cq_tx(q, 'T');
    rdcu_cq_ctx(q, 'I');
    rdcu_cq_rx(q, 'R', 0);
    check(rdcu_comd_cflush(&d, 0, 0) == 0 && usb.next == 6 &&
          usb.sent[3].flags == 4 && usb.sent[4].flags == 4 && !usb.sent[5].flags &&
          usb.tx_before[4] == 1 && !usb.tx_before[5] && q->txim && q->rxcount == 1,
          "TX purge commits only its own accepted boundary, awaits its applied count and keeps the immediate byte");
    if (usb.next == 6)
        check(rdcu_comd_cflush(&d, 0, 1) == 0 && usb.next == 9 &&
              usb.sent[6].flags == 8 && usb.sent[7].flags == 8 && !usb.sent[8].flags &&
              usb.rx_before[7] == 1 && !usb.rx_before[8] && !q->rxcount,
              "RX purge commits only its own accepted boundary and awaits its applied count");
    if (usb.next == 9)
        rdcu_comd_trmcom(&d, 0);
    locked();
}

static void usb_purge_retries(void)
{
    struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK,
        {0, RDCU_E_BUSY, USB_REPLY_AX, 1, 0, 0, 0, 0, 0, 0},
        {0, 0, 0, 1, 0, 0, 254, 0, 5, 0},
        {0, RDCU_E_BUSY, USB_REPLY_AX, 1, 0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0, 0, 0, 4, 0}, RELEASE
    };
    struct rdcu_cq *q = &d.uart[0].cq;
    unsigned i, limit;
    int result;

    for (i = 0; i < 4; i++) {
        limit = i < 2 ? 10 : 2000;
        steps[6].elapsed = limit - 3 - !(i & 1);
        usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
        dcb.CtsTimeout = i < 2 ? 10 : 3000;
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open before purge retries");
        rdcu_cq_tx(q, 'T');
        rdcu_cq_ctx(q, 'I');
        result = rdcu_comd_cflush(&d, 0, 0);
        check(usb.next == 7 && usb.sent[3].flags == 4 && usb.sent[4].flags == 4 &&
              !usb.sent[5].flags && !usb.sent[6].flags &&
              usb.tx_before[4] == 1 && !usb.tx_before[5] && !q->txcount && q->txim,
              "purge retries BUSY before and after acceptance without resubmission");
        check(result == ((i & 1) ? (int)RDCU_COMD_INVALID : 0),
              "purge application must precede the shorter deadline");
        if (usb.next == 7)
            rdcu_comd_trmcom(&d, 0);
        locked();
    }
}

static void usb_purge_with_failed_settings(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, CONTROL_STAGE(1),
        {0, 0, 0, 0, 1, 1, 255, 0, 12, 0},
        {0, 0, 0, 0, 1, 1, 254, 0, 13, 0},
        {0, 0, 0, 0, 1, 1, 0, 0, 12, 0}, RELEASE
    };
    struct rdcu_cq *q = &d.uart[0].cq;

    usb_script(RDCU_COMD_REAL, steps, sizeof(steps) / sizeof(steps[0]));
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open before failed settings");
    check(rdcu_comd_setcom(&d, 0, &dcb) == IE(HARDWARE) && usb.next == 5,
          "settings failure is reported before purge");
    rdcu_cq_tx(q, 'T');
    rdcu_cq_ctx(q, 'I');
    check(rdcu_comd_cflush(&d, 0, 0) == 0 && usb.next == 7 &&
          !q->txcount && q->txim && !usb.sent[6].flags,
          "settings failure cannot hide a committed purge and its applied count");
    if (usb.next == 7)
        rdcu_comd_trmcom(&d, 0);
    locked();
}

static void usb_initialize_channels(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK,
        {3, 0, 0, 0, 0, 0, 255, 0, 4, 0}, RELEASE
    };
    struct rdcu_cq_comstat status;

    usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
    usb.track_events = 1;
    usb.event_counter = 255;
    dcb.fParity = 0;
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open with a wrapped initialization event");
    check(usb.sent[1].ack_parity == 255 && usb.sent[2].ack_parity == 0 &&
          usb.event_mirror == 0 && (d.uart[0].cq.err & ERROR(RXPARITY)),
          "initialization acknowledges only received channels after latching events");
    check(rdcu_comd_stacom(&d, 0, &status) == ERROR(RXPARITY),
          "initialization retains the wrapped event for USER");
    rdcu_comd_trmcom(&d, 0);
    locked();
}

static void usb_parity_channels(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK,
        {3, 0, 0, 0, 0, 0, 255, 0, 4, 0},
        OPEN_ACK, {3, 0, 0, 0, 0, 0, 255, 0, 4, 0}, RELEASE
    };
    struct rdcu_cq *q = &d.uart[0].cq;
    unsigned i;
    int result;

    for (i = 0; i < 2; i++) {
        usb_script(RDCU_COMD_REAL, steps, sizeof(steps) / sizeof(steps[0]));
        dcb.ByteSize = 8;
        dcb.StopBits = 0;
        dcb.fParity = i;
        dcb.fNull = dcb.fPeChar = 1;
        dcb.PeChar = 0;
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open before USB parity");
        usb.data_spans = 1;
        usb.movement[3].line = 2;
        usb.movement[3].parity = usb.movement[4].parity = usb.movement[5].parity = 1;
        check(rdcu_comd_stacom(&d, 0, 0) == ERROR(RXPARITY),
              "USB standalone parity is latched independently of fParity");
        usb.movement[4].returned = 1;
        usb.movement[4].pairs[0] = 'P';
        usb.movement[4].pairs[1] = 0x82;
        result = rdcu_comd_reccom(&d, 0);
        check(result == (i ? -2 : 'P') && !q->rxcount,
              "USB null filtering follows attributed parity substitution");
        check(rdcu_comd_stacom(&d, 0, 0) == 0 && usb.sent[4].ack_parity == 1,
              "an associated byte does not relatch the cleared parity channel");
        rdcu_comd_trmcom(&d, 0);
        locked();
    }
}

static void usb_invalid_movement(void)
{
    static const char *const names[] = {
        "ambiguous movement retires the session after DOS committed",
        "ambiguous movement retires the session without a DOS commit",
        "a foreign reply cannot commit counts",
        "a wrong generation cannot commit counts",
        "RX beyond the reserved room commits neither count",
        "TX beyond the offer commits neither count"
    };
    struct usb_reply steps[] = {TAKE, STAGE, OPEN_ACK, OPEN_ACK, RELEASE};
    struct rdcu_cq *q = &d.uart[0].cq;
    struct rdcu_cq_comstat status;
    char guarded[] = {'<', 'R', '.', '>'}, tx[8];
    struct rdcu_comd_queues buffers;
    unsigned i;

    buffers.rx = guarded + 1;
    buffers.rxsize = 2;
    buffers.tx = tx;
    buffers.txsize = sizeof(tx);
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        steps[3].shape = i < 2 ? USB_REPLY_BAD_LENGTH :
                         i == 2 ? USB_REPLY_WRONG_TOKEN :
                         i == 3 ? USB_REPLY_WRONG_GENERATION : 0;
        usb_script(RDCU_COMD_REAL, steps, sizeof(steps) / sizeof(steps[0]));
        dcb.ByteSize = 8;
        dcb.StopBits = 0;
        dcb.XoffLim = 2;
        guarded[1] = 'R';
        guarded[2] = '.';
        check(rdcu_comd_setque(&d, 0, &buffers) == 0 &&
              rdcu_comd_inicom(&d, 0, &dcb) == 0, "open before invalid movement");
        usb.data_spans = 1;
        rdcu_cq_rx(q, 'R', 0);
        rdcu_cq_tx(q, 'T');
        rdcu_cq_ctx(q, 'I');
        usb.commit_movement = i == 0;
        usb.movement[3].taken = i == 1 ? 0 : i == 5 ? 4 : 2;
        usb.movement[3].returned = i == 4 ? 2 : 1;
        usb.movement[3].pairs[0] = 'X';
        usb.movement[3].pairs[2] = 'Y';
        check(rdcu_comd_write(&d, 0, "F", 1) == 0 &&
              q->rxcount == 1 && q->rxput == 1 && !memcmp(guarded, "<R.>", 4) &&
              !q->txget && (i >= 2 || (q->err & ERROR(MODE))), names[i]);
        check(usb.sent[3].rx_room == 1 &&
              (i == 0 ? usb.committed == 2 && !memcmp(usb.committed_bytes, "IT", 2) :
                        usb.committed == 0), "fixture accounts for DOS movement");
        if (d.uart[0].usb_ended) {
            check(rdcu_comd_stacom(&d, 0, &status) == ERROR(MODE) &&
                  status.cbInQue == 1 && !status.cbOutQue && !q->txcount &&
                  !q->txim && rdcu_comd_write(&d, 0, "F", 1) == 0 && usb.next == 4,
                  "status reports session failure and no offered byte is replayed");
        }
        if (usb.next == 4)
            rdcu_comd_trmcom(&d, 0);
        locked();
    }
}

static void usb_output_completion(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, OPEN_ACK, OPEN_ACK, OPEN_ACK,
        {3, 0, 0, 0, 0, 0, 255, 0, 4, 0},
        {3, 0, 0, 0, 0, 0, 255, 0, 4, 0},
        {3, 0, 0, 0, 0, 0, 255, 0, 4, 0},
        {3, 0, 0, 0, 0, 0, 255, 0, 4, 0}, RELEASE
    };
    struct rdcu_cq *q = &d.uart[0].cq;
    struct rdcu_cq_comstat status;
    unsigned empty = RDCU_CQ_EV_TXEMPTY;

    usb_script(RDCU_COMD_REAL, steps, sizeof(steps) / sizeof(steps[0]));
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open before USB completion");
    usb.data_spans = 1;
    rdcu_comd_cevt(&d, 0, empty);
    usb.movement[3].taken = 1;
    usb.movement[3].ring = 1;
    check(rdcu_comd_ctx(&d, 0, 'I') == 0 && usb.offered[3][0] == 'I' &&
          !q->txim && !(q->evt & empty), "new immediate byte succeeds only on acceptance");
    check(rdcu_comd_ctx(&d, 0, 'J') == 0 && q->txim && q->tximc == 'J' && !q->txcount,
          "a new immediate byte the device refuses waits in the immediate slot");
    /* The next transfer would free the slot, but $SNDIMM tests the slot
       on entry: the second byte is refused with nothing offered. */
    usb.movement[5].taken = 2;
    usb.movement[5].ring = 1;
    check(rdcu_comd_ctx(&d, 0, 'K') == 0x4000 && usb.next == 5 &&
          q->txim && q->tximc == 'J',
          "a second immediate byte answers 4000h on entry while the slot is occupied");
    check(rdcu_comd_sndcom(&d, 0, 'L') == 0 && usb.next == 6 &&
          !memcmp(usb.offered[5], "JL", 2) && !q->txim && !q->txcount,
          "the waiting immediate byte goes out first with the next transfer");
    usb.movement[6].flow = RDCU_SERXFER_FLOW_TX_HALTED | RDCU_SERXFER_FLOW_BRIDGE_IDLE;
    usb.movement[7].flow = usb.movement[8].flow = usb.movement[9].flow =
        RDCU_SERXFER_FLOW_BRIDGE_IDLE;
    usb.movement[7].inflight = 1;
    (void)rdcu_comd_stacom(&d, 0, &status);
    check(!(q->evt & empty), "a halted snapshot does not signal completion");
    (void)rdcu_comd_stacom(&d, 0, &status);
    check(status.cbOutQue == 1 && !(q->evt & empty), "submitted data delays completion");
    (void)rdcu_comd_stacom(&d, 0, &status);
    check(!status.cbOutQue && (rdcu_comd_cevtget(&d, 0, empty) & empty),
          "the idle bridge signals the transition to zero exactly once");
    (void)rdcu_comd_stacom(&d, 0, &status);
    check(!(q->evt & empty), "an idle reread does not repeat TXEMPTY");
    rdcu_comd_trmcom(&d, 0);
    locked();
}

/* The rig's held-output sequence. SETXOFF keeps the queue and the
   immediate byte with USER, as XmitEmpty's CannotXmit does on a UART:
   the overflow, the counts, SETQUE and the flush then answer as stock. */
static void usb_held_output(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, CONTROL_STAGE(1), CONTROL_ACK(1),
        OPEN_ACK, OPEN_ACK, OPEN_ACK, OPEN_ACK, OPEN_ACK, OPEN_ACK, OPEN_ACK,
        OPEN_ACK, OPEN_ACK, OPEN_ACK,
        {0, 0, 0, 0, 1, 1, 255, 0, 5, 0}, {0, 0, 0, 0, 1, 1, 0, 0, 4, 0},
        CONTROL_STAGE(2), CONTROL_ACK(2), OPEN_ACK, RELEASE
    };
    static char new_rx[4], new_tx[4];
    struct rdcu_cq *q = &d.uart[0].cq;
    struct rdcu_cq_comstat status;
    struct rdcu_comd_queues replacement;
    unsigned i;
    int ok = 1;

    usb_script(RDCU_COMD_REAL, steps, sizeof(steps) / sizeof(steps[0]));
    d.host.win31 = 0;
    check(queues(0, 4) == 0, "held output has four-byte USER queues");
    dcb.BaudRate = 9600;
    dcb.ByteSize = 8;
    dcb.Parity = dcb.StopBits = 0;
    if (rdcu_comd_inicom(&d, 0, &dcb) || !d.uart[0].usb_opened) {
        check(0, "open before the held output");
        locked();
        return;
    }
    usb.data_spans = 1;
    for (i = 4; i <= 16; i++)
        usb.movement[i].flow = RDCU_SERXFER_FLOW_MANUAL_HOLD;
    check(rdcu_comd_cextfcn(&d, 0, RDCU_CQ_SETXOFF) == 0 &&
          q->xoff_held == RDCU_CQ_HELD_APP, "SETXOFF holds the USB output");
    for (i = 0; i < 4; i++)
        ok = rdcu_comd_sndcom(&d, 0, 'T') == 0 && ok;
    check(ok && q->txcount == 4 && !memcmp(tx[0], "TTTT", 4) && !usb.sent[5].tx_count &&
          !usb.sent[8].tx_count, "a held output offers nothing and queues in USER's buffer");
    check(rdcu_comd_ctx(&d, 0, '!') == 0 && q->txim && q->tximc == '!' &&
          !usb.sent[9].tx_count, "a held immediate byte waits in the slot");
    check(rdcu_comd_ctx(&d, 0, '?') == 0x4000 && q->tximc == '!' && !usb.sent[10].tx_count,
          "a second held immediate byte answers 4000h");
    check(rdcu_comd_sndcom(&d, 0, 'O') == (int)ERROR(TXFULL) && q->txcount == 4,
          "sndcom on the full held queue answers CE_TXFULL");
    memset(&status, 0xA5, sizeof(status));
    check(rdcu_comd_stacom(&d, 0, &status) == ERROR(TXFULL) &&
          status.status == (RDCU_CQ_CSTF_XOFFHOLD | RDCU_CQ_CSTF_TXIM) &&
          status.cbOutQue == 4 && !status.cbInQue,
          "status reports the overflow and counts the queue without the immediate byte");
    check(rdcu_comd_stacom(&d, 0, &status) == 0 &&
          status.status == (RDCU_CQ_CSTF_XOFFHOLD | RDCU_CQ_CSTF_TXIM) &&
          status.cbOutQue == 4, "the overflow error clears and the hold stays");
    replacement.rx = new_rx;
    replacement.tx = new_tx;
    replacement.rxsize = replacement.txsize = sizeof(new_tx);
    check(!rdcu_comd_setque(&d, 0, &replacement) && !q->txcount && q->txim &&
          !memcmp(tx[0], "TTTT", 4),
          "SETQUE discards the held queue and keeps the immediate byte");
    check(rdcu_comd_sndcom(&d, 0, 'V') == 0 && q->txcount == 1 && new_tx[0] == 'V' &&
          tx[0][0] == 'T', "a held byte goes into the replacement queue");
    check(rdcu_comd_cflush(&d, 0, 0) == 0 && usb.next == 17 && !q->txcount &&
          q->txim && q->tximc == '!', "TX flush keeps the waiting immediate byte");
    for (i = 4, ok = 1; i < 19; i++)
        ok = !usb.sent[i].tx_count && ok;
    check(ok, "a held immediate byte is never offered while the hold lasts");
    usb.movement[19].taken = 1;
    check(rdcu_comd_cextfcn(&d, 0, RDCU_CQ_SETXON) == 0 && usb.next == 20 && !q->xoff_held &&
          usb.sent[19].tx_count == 1 && usb.offered[19][0] == '!' && !q->txim,
          "SETXON offers the waiting immediate byte at once");
    check(rdcu_comd_trmcom(&d, 0) == 0, "close after the held output");
    locked();
}

/* Without input flow control a UART's DataAvail drops what the full
   queue cannot take and latches CE_RXOVER. The device's bytes are all
   taken, and a full queue's status pulls them. */
static void usb_rx_overflow(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, OPEN_ACK, {3, 0, 0, 0, 0, 0, 255, 0, 4, 0},
        OPEN_ACK, OPEN_ACK, RELEASE
    };
    struct rdcu_cq *q = &d.uart[0].cq;
    struct rdcu_cq_comstat status;

    usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
    check(queues(0, 4) == 0, "overflow has a four-byte receive queue");
    dcb.fOutX = dcb.fOutxDsrFlow = dcb.fDtrflow = 0;
    dcb.ByteSize = 8;
    dcb.StopBits = 0;
    dcb.fParity = 0;
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open without input flow control");
    usb.data_spans = 1;
    usb.movement[3].returned = 3;
    usb.movement[3].pairs[0] = 'a';
    usb.movement[3].pairs[2] = 'b';
    usb.movement[3].pairs[4] = 'c';
    check(rdcu_comd_reccom(&d, 0) == 'a' && usb.sent[3].rx_room == 1024 &&
          usb.sent[3].user_rx_free == 4 && q->rxcount == 2,
          "an unpaced port asks for every byte the device holds");
    check(!rdcu_comd_stacom(&d, 0, &status) && status.cbInQue == 2 && usb.next == 5,
          "status of a queue with room reads STATUS only");
    rdcu_cq_rx(q, 'd', 0);
    rdcu_cq_rx(q, 'e', 0);
    usb.movement[5].returned = 3;
    usb.movement[5].pairs[0] = 'X';
    usb.movement[5].pairs[2] = 'Y';
    usb.movement[5].pairs[4] = 'Z';
    check(rdcu_comd_stacom(&d, 0, &status) == ERROR(RXOVER) && status.cbInQue == 4 &&
          usb.next == 6 && usb.sent[5].rx_room == 1024 &&
          q->rx[(q->rxget + 3) % 4] == 'e',
          "a full queue's status takes the device's bytes and the excess overflows");
    check(!rdcu_comd_stacom(&d, 0, &status) && status.cbInQue == 4 && usb.next == 7,
          "the overflow is reported once");
    check(!rdcu_comd_trmcom(&d, 0), "close after the overflow");
    locked();
}

/* The image sets the failure gate as it completes a snapshot. A failure
   reported for the refused settings must not refuse the next ones. */
static void usb_settings_after_refusal(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, CONTROL_STAGE(1), {0, 0, 0, 0, 1, 1, 255, 0, 12, 0},
        {0, 0, 0, 0, 2, 1, 255, 0, 12, 4}, {0, 0, 0, 0, 2, 2, 255, 0, 4, 0}, RELEASE
    };
    struct rdcu_comd_events *events;
    unsigned calls;

    usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open before a refused setting");
    dcb.BaudRate = 3;
    check(rdcu_comd_setcom(&d, 0, &dcb) == IE(HARDWARE) && usb.next == 5 &&
          rdcu_comd_getdcb(&d, 0)->BaudRate == 3,
          "the device's refusal fails SETCOM and keeps the staged DCB");
    dcb.BaudRate = 9600;
    check(rdcu_comd_setcom(&d, 0, &dcb) == 0 && usb.next == 7 &&
          rdcu_comd_getdcb(&d, 0)->BaudRate == 9600,
          "the gate left by the refusal does not refuse the next settings");
    events = rdcu_comd_cevt(&d, 0, 0xFFFF);
    d.uart[0].cq.evt |= RDCU_CQ_EV_RXCHAR;
    check(events && !rdcu_comd_trmcom(&d, 0), "close with an event in the word");
    calls = usb.calls;
    check(queues(0, 8) == 0 && rdcu_comd_cevt(&d, 0, 0) == events &&
          events->word == RDCU_CQ_EV_RXCHAR && events->modem == 0xb0,
          "a closed USB port keeps its event block through SETQUE");
    events->word |= RDCU_CQ_EV_TXEMPTY;
    check(rdcu_comd_cevtget(&d, 0, RDCU_CQ_EV_RXCHAR) ==
          (RDCU_CQ_EV_RXCHAR | RDCU_CQ_EV_TXEMPTY) && events->word == RDCU_CQ_EV_TXEMPTY &&
          rdcu_comd_cevtget(&d, 0, 0xFFFF) == RDCU_CQ_EV_TXEMPTY && !events->word &&
          usb.calls == calls,
          "a closed USB port's cevtget reads and clears the word $EVT gave");
    check(rdcu_comd_ctx(&d, 0, 'A') == 0 && rdcu_comd_ctx(&d, 0, 'B') == 0x4000 &&
          rdcu_comd_cextfcn(&d, 0, RDCU_CQ_SETDTR) == 0 &&
          rdcu_comd_cflush(&d, 0, 0) == 0 && rdcu_comd_cclrbrk(&d, 0) == 0 &&
          rdcu_comd_stacom(&d, 0, 0) == 0 && rdcu_comd_enable(&d, 0, 0, 0, 0) == 1 &&
          usb.calls == calls, "a closed USB port answers from its record without a DOS call");
    locked();
}

static void usb_removal(void)
{
    struct usb_reply steps[] = { TAKE, STAGE, OPEN_ACK,
        {3, RDCU_E_NODEV, 0, 0, 0, 0, 0, 0, 0, 0} };
    struct rdcu_cq *q = &d.uart[0].cq;
    struct rdcu_cq_comstat status;
    unsigned i;

    for (i = 0; i < 2; i++) {
        steps[3].status = i ? RDCU_E_AWAY : RDCU_E_NODEV;
        usb_script(RDCU_COMD_REAL, steps, sizeof(steps) / sizeof(steps[0]));
        dcb.ByteSize = 8;
        dcb.StopBits = 0;
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open before loss of attachment");
        rdcu_cq_rx(q, 'R', 0);
        rdcu_cq_tx(q, 'T');
        rdcu_cq_ctx(q, 'I');
        check(rdcu_comd_stacom(&d, 0, &status) == ERROR(MODE) &&
              !status.cbOutQue && status.cbInQue == 1 && !q->txcount && !q->txim,
              i ? "AWAY clears USER output and retains USER input" :
                  "ABSENT clears USER output and retains USER input");
        check(rdcu_comd_sndcom(&d, 0, 'X') == (int)ERROR(MODE) &&
              rdcu_comd_ctx(&d, 0, 'I') == (int)ERROR(MODE) &&
              rdcu_comd_reccom(&d, 0) == 'R' && usb.next == 4,
              "terminal handles refuse writes and drain only retained input");
        locked();
    }
}

static void usb_open_gates(void)
{
    static const char *const names[] = {
        "open awaits the applied settings count",
        "open awaits the applied TX purge count",
        "open awaits the applied RX purge count",
        "open awaits the released initial gates"
    };
    struct usb_reply steps[] = { TAKE, STAGE, OPEN_ACK, OPEN_ACK, RELEASE };
    const struct usb_reply ack = OPEN_ACK;
    unsigned i;

    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
        steps[2] = ack;
        switch (i) {
        case 0: steps[2].applied--; break;
        case 1: steps[2].tx--; break;
        case 2: steps[2].rx--; break;
        case 3: steps[2].gates = 0; break;
        }
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0 && usb.next == 4, names[i]);
        if (usb.next == 4)
            (void)rdcu_comd_trmcom(&d, 0);
        locked();
    }
}

static void usb_open_clocks(void)
{
    struct usb_reply steps[] = { TAKE, STAGE, OPEN_ACK, RELEASE };
    unsigned i;

    for (i = 0; i < 5; i++) {
        int expired = (i & 1) != 0 || i == 4;
        int result;

        usb_script(RDCU_COMD_REAL, steps, sizeof(steps) / sizeof(steps[0]));
        if (i < 2) {
            usb.bios_time = 1;
            usb.bios.tick = 0x1800B0UL - 35;
            steps[2].elapsed = expired ? 37 : 36;
        } else if (i == 4) {
            usb.bios_time = 1;
            usb.bios.tick = 0x1800B0UL - 273;
            steps[2].elapsed = 546;
        } else {
            hw.now = ULONG_MAX - 999;
            steps[2].elapsed = expired ? 2000 : 1999;
        }
        result = rdcu_comd_inicom(&d, 0, &dcb);
        if (expired)
            check(result == IE(HARDWARE) && usb.releases == 1 && usb.next == 4,
                  i < 2 ? "late BIOS midnight acknowledgement expires open" :
                  i == 4 ? "long BIOS midnight call expires open" :
                           "late millisecond wrap acknowledgement expires open");
        else {
            check(result == 0 && usb.next == 3,
                  i < 2 ? "timely BIOS midnight acknowledgement opens" :
                          "timely millisecond wrap acknowledgement opens");
            if (!result)
                (void)rdcu_comd_trmcom(&d, 0);
        }
        locked();
    }
}

static void usb_watermarks(void)
{
    static const struct usb_reply open_close[] = { TAKE, STAGE, OPEN_ACK, RELEASE };
    struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, CONTROL_STAGE(1), CONTROL_ACK(1),
        CONTROL_STAGE(2), CONTROL_ACK(2), CONTROL_STAGE(3), CONTROL_ACK(3), RELEASE
    };
    unsigned i;

    /* $SETCOM checks neither limit against QInSize. The image bounds the
       thresholds it uses by the capacity, so the DCB goes out as given. */
    for (i = 0; i < 2; i++) {
        usb_script(RDCU_COMD_STANDARD, open_close,
                   sizeof(open_close) / sizeof(open_close[0]));
        dcb.fInX = 1;
        usb.watermark_on_take = i + 1;
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0 &&
              (i ? usb.sent[1].xoff_lim : usb.sent[1].xon_lim) == 9 &&
              usb.sent[1].user_rx_capacity == 8 &&
              !rdcu_comd_trmcom(&d, 0) && usb.next == 4 && usb.releases == 1,
              i ? "open sends XoffLim above USER capacity unchanged" :
                  "open sends XonLim above USER capacity unchanged");
        locked();
    }

    usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0 && queues(0, 3) == 0,
          "watermark fixture replaces the live USER queues");
    dcb.fInX = 1;
    dcb.XoffLim = 4;
    check(rdcu_comd_setcom(&d, 0, &dcb) == 0 && usb.next == 5 &&
          usb.sent[3].xoff_lim == 4 && usb.sent[3].user_rx_capacity == 3,
          "SETCOM sends XoffLim above replacement capacity unchanged");
    dcb.XonLim = 4;
    dcb.XoffLim = 1;
    check(rdcu_comd_setcom(&d, 0, &dcb) == 0 && usb.next == 7 &&
          usb.sent[5].xon_lim == 4 && usb.sent[5].user_rx_capacity == 3,
          "SETCOM sends XonLim above replacement capacity unchanged");
    dcb.XonLim = dcb.XoffLim = 3;
    check(rdcu_comd_setcom(&d, 0, &dcb) == 0 && usb.next == 9 &&
          usb.sent[7].xon_lim == 3 && usb.sent[7].xoff_lim == 3 &&
          usb.sent[7].user_rx_capacity == 3,
          "SETCOM preserves watermarks at the USER capacity on the wire");
    (void)rdcu_comd_trmcom(&d, 0);
    locked();
}

static void usb_take_recovery(void)
{
    struct usb_reply take[] = { TAKE, RELEASE };
    static const unsigned conditional_shapes[] = { USB_REPLY_BAD_STATUS, USB_REPLY_WRONG_TOKEN };
    unsigned mode, flags, i;
    int released;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        usb_script(mode, take, 2);
        take[0].shape = USB_REPLY_BAD_LENGTH;
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
              usb.next == 2 && usb.releases == 1 && !usb.selector,
              "short committed TAKE releases its attested token");

        usb_script(mode, take, 1);
        take[0].shape = USB_REPLY_BAD_STATUS;
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
              usb.next == 1 && !usb.releases && !usb.selector && !d.uart[0].usb_token,
              "untrusted fresh TAKE defers to resident session end or expiry");

        usb_script(mode, take, 1);
        take[0].shape = USB_REPLY_TRUNCATED_IDENTITY;
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
              usb.next == 1 && !usb.releases && !usb.selector,
              "TAKE shorter than its identity cannot attest ownership");

        usb_script(mode, take, 1);
        take[0].shape = USB_REPLY_AX_PAYLOAD;
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
              usb.next == 1 && !usb.releases && !usb.selector,
              "AX-only fresh TAKE cannot attest ownership");
        locked();

        for (i = 0; i < sizeof(conditional_shapes) / sizeof(conditional_shapes[0]); i++) {
            usb_script(mode, take, 2);
            take[0].shape = conditional_shapes[i];
            take[1].status = RDCU_E_BUSY;
            take[1].work = RDCU_SERXFER_WORK_MISMATCH;
            check(comd_usb_refresh(&d, 0) == 3, "map untrusted conditional take fixture");
            d.uart[0].usb_slot = 3;
            usb.release_token = usb.ended = 0x11223303UL;
            flags = comd_enter(&d);
            check(usb_reserve(&d, flags), "reserve the untrusted conditional take frame");
            comd_leave(&d, flags);
            check(!usb_initialize(&d, &d.uart[0], &dcb, hw.now, usb.ended),
                  "untrusted conditional TAKE refuses initialization");
            released = usb_release(&d, &d.uart[0]);
            check(released && usb.releases == 1 && usb.sent[1].token == usb.ended,
                  i ? "TAKE with mismatched generation cleans up only the request token" :
                      "untrusted conditional TAKE cleans up only the request token");
            flags = comd_enter(&d);
            d.usb.busy = 0;
            comd_leave(&d, flags);
            rdcu_comd_shutdown(&d, 0);
        }
        take[1].status = take[1].work = 0;
        locked();
    }
}

static void usb_break_retry(void)
{
    static const char *const retry_names[] = {
        "retried clear break waits after timeout", "retried set break waits after timeout",
        "retried clear break waits after failed acknowledgement",
        "retried set break waits after failed acknowledgement"
    };
    struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, CONTROL_STAGE(1), CONTROL_ACK(1),
        CONTROL_STAGE(2), CONTROL_ACK(2), CONTROL_ACK(2), CONTROL_ACK(2),
        RELEASE
    };
    unsigned i, at, wanted, wire;
    int first, retry;

    for (i = 0; i < sizeof(retry_names) / sizeof(retry_names[0]); i++) {
        const struct usb_reply stage = CONTROL_STAGE(2), ack = CONTROL_ACK(2);
        const struct usb_reply release = RELEASE;
        struct usb_reply initial[] = { CONTROL_STAGE(1), CONTROL_ACK(1) };

        wanted = i & 1;
        wire = wanted ? RDCU_SERXFER_F_BREAK : 0;
        at = wanted ? 3 : 5;
        steps[3] = initial[0];
        steps[4] = initial[1];
        steps[at] = stage;
        steps[at + 1] = ack;
        steps[at + 1].applied--;
        if (i < 2)
            steps[at + 1].elapsed = 2000;
        else {
            steps[at + 1].shape = USB_REPLY_AX;
            steps[at + 1].status = RDCU_E_BUSY;
        }
        steps[at + 2] = ack;
        steps[at + 2].applied--;
        steps[at + 3] = ack;
        steps[at + 4] = release;
        usb_script(RDCU_COMD_STANDARD, steps, at + 5);
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open before retrying break");
        if (!wanted)
            check(rdcu_comd_csetbrk(&d, 0) == 0, "apply break before retrying clear");
        first = wanted ? rdcu_comd_csetbrk(&d, 0) : rdcu_comd_cclrbrk(&d, 0);
        check(first == (int)RDCU_COMD_INVALID && usb.next == at + 2,
              "unapplied break reports failure on the first call");
        retry = wanted ? rdcu_comd_csetbrk(&d, 0) : rdcu_comd_cclrbrk(&d, 0);
        check(retry == 0 && usb.next == at + 4 &&
              usb.sent[at + 2].flags == wire && usb.sent[at + 3].flags == wire,
              retry_names[i]);
        if (usb.next == at + 4)
            (void)rdcu_comd_trmcom(&d, 0);
        locked();
    }
}

static void usb_assignment_lifetime(void)
{
    unsigned i;

    for (i = 0; i < 4; i++) {
        usb_setup(RDCU_COMD_STANDARD);
        check(queues(0, 8) == 0, "assignment lifetime has valid USER queues");
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
              !hw.io && !hw.installs[4], "learn assigned empty COM1");

        usb.request_status = 0x0100;
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
              !hw.io && !hw.installs[4], "invalid reply preserves the known assignment");
        usb.request_status = 0;
        usb.public_block[0x10 + RDCU_PB_STATE] = RDCU_ST_NOHC;
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
              !hw.io && !hw.installs[4] && usb.ports == 2,
              "stopped installation preserves the known assignment without PORTS");
        usb.public_block[0x10 + RDCU_PB_STATE] = RDCU_ST_SERVING;
        switch (i) {
        case 0:
            usb.length = 0;
            break;
        case 1:
            usb.rows[1] = 2;
            break;
        case 2:
            usb.installation_segment++;
            usb.status = RDCU_E_BUSY;
            usb.ax_only = 1;
            break;
        case 3:
            usb.bad_install = 1;
            break;
        }
        check(queues(0, 8) == 0, "install new queues before reopening on the UART");
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0 && d.uart[0].open &&
              hw.io && hw.installs[4] == 1,
              "replaced list or installation clears old assignment and permits UART");
    }
}

/* End the fourth row at a page boundary. All four rows are valid, so
   an unchecked fifth row must touch the protected page. */
static jmp_buf usb_row_fault;

static void usb_row_overread(int sig)
{
    (void)sig;
    longjmp(usb_row_fault, 1);
}

static void usb_row_boundary(void)
{
    unsigned char *pages;
    unsigned page, i;
#ifdef __NT__
    SYSTEM_INFO system;
    DWORD previous;

    GetSystemInfo(&system);
    page = system.dwPageSize;
    pages = VirtualAlloc(NULL, 2u * page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (pages && !VirtualProtect(pages + page, page, PAGE_NOACCESS, &previous)) {
        VirtualFree(pages, 0, MEM_RELEASE);
        pages = NULL;
    }
#else
    page = (unsigned)sysconf(_SC_PAGESIZE);
    pages = mmap(NULL, 2u * page, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (pages == MAP_FAILED)
        pages = NULL;
    else if (mprotect(pages + page, page, PROT_NONE) != 0) {
        munmap(pages, 2u * page);
        pages = NULL;
    }
#endif
    check(pages != NULL, "create protected PORTS row boundary");
    if (!pages)
        return;
    usb_setup(RDCU_COMD_REAL);
    usb.stage_memory = pages + page - RDCU_SERXFER_STAGE_RESULT - 128;
    for (i = 0; i < 4; i++) {
        usb.stage_memory[RDCU_SERXFER_STAGE_RESULT + i * RDCU_SERPORT_BYTES] = (unsigned char)i;
        usb.stage_memory[RDCU_SERXFER_STAGE_RESULT + i * RDCU_SERPORT_BYTES + 1] = (unsigned char)(i + 1);
    }
    usb.length = 128;
    check(comd_usb_refresh(&d, 3) == 3, "protected PORTS span accepts all four rows");
    usb.length = 160;
    signal(SIGSEGV, usb_row_overread);
    if (setjmp(usb_row_fault) == 0)
        check(comd_usb_refresh(&d, 0) == COMD_USB_INVALID && usb.ports == 2,
              "reject oversized PORTS reply at the protected span");
    else
        check(0, "PORTS parser read past the protected row boundary");
    signal(SIGSEGV, SIG_DFL);
#ifdef __NT__
    VirtualFree(pages, 0, MEM_RELEASE);
#else
    munmap(pages, 2u * page);
#endif
}


/* Compile the real helper's broker, callbacks, and loop against Win16
   USER and KERNEL seams. Module and transient instance handles differ. */
typedef unsigned csv_handle;
typedef unsigned short csv_word;
typedef unsigned long csv_dword;
typedef struct {
    unsigned window, message, word;
    long value;
} csv_msg;
typedef void (*csv_proc)(void);
static csv_handle csv_module(const char *name);
static csv_proc csv_entry(csv_handle module, const char *name);

#undef WINAPI
#undef CALLBACK
#undef MAKEINTRESOURCE
#undef GetModuleHandle
#undef GetProcAddress
#undef WM_NCDESTROY
#undef WM_QUERYENDSESSION
#undef WM_ENDSESSION
#undef WM_TIMER
#undef WM_NULL
#undef TIMERPROC
#undef WS_POPUP
#define WINAPI
#define CALLBACK
#define __export
#define __far
#define HWND csv_handle
#define HINSTANCE csv_handle
#define HMODULE csv_handle
#define HMENU csv_handle
#define WORD csv_word
#define DWORD csv_dword
#define BOOL int
#define UINT unsigned
#define WPARAM unsigned
#define LPARAM long
#define LRESULT long
#define LPCSTR const char *
#define LPSTR char *
#define LPMSG csv_msg *
#define MSG csv_msg
#define ATOM unsigned
#define WNDCLASS csv_msg
#define MAKEINTRESOURCE(x) ((const char *)(unsigned long)(x))
#define GetModuleHandle csv_module
#define GetProcAddress csv_entry
#define WM_NCDESTROY 0x0082u
#define WM_QUERYENDSESSION 0x0011u
#define WM_ENDSESSION 0x0016u
#define WM_TIMER 0x0113u
#define TIMERPROC csv_proc
#define WM_NULL 0u
#define WS_POPUP 0x80000000UL
#define RDCU_CSV_HOST
#include "rdcucsv.c"

/* Exercise the driver's actual claim loop with the helper above. */
static csv_handle claim_module(const char *name);
static csv_proc claim_entry(csv_handle module, const char *name);
static unsigned long host_now(void *ctx);

#undef GetModuleHandle
#undef GetProcAddress
#define GetModuleHandle claim_module
#define GetProcAddress claim_entry
#undef SW_HIDE
#define SW_HIDE 0
#define com_cli() enter_host(0)
#define com_flags(flags) leave_host(0, flags)
typedef BOOL (WINAPI *com_post_fn)(HWND, UINT, WPARAM, LPARAM);
static com_post_fn post_message;
static void switch_trace(unsigned event, unsigned value);
static void watch_open_trace(void);
static void expect_open_traces(const char *codes);

#define host_switch_trace switch_trace
static char settings_log[64];
static unsigned settings_log_len;

static void settings_out(unsigned port, unsigned byte)
{
    check(port == 0xe9, "COMM trace writes only to E9");
    if (settings_log_len + 1 < sizeof(settings_log)) {
        settings_log[settings_log_len++] = (char)byte;
        settings_log[settings_log_len] = 0;
    }
}

#define outp settings_out
#define RDCU_COMM_HOST
#include "rdcucomm.c"
#undef outp
#undef host_switch_trace
#undef com_flags
#undef com_cli
#undef __export
#undef __far
#undef HWND
#undef HINSTANCE
#undef HMODULE
#undef HMENU
#undef WORD
#undef DWORD
#undef BOOL
#undef UINT
#undef WPARAM
#undef LPARAM
#undef LRESULT
#undef LPCSTR
#undef LPSTR
#undef LPMSG
#undef MSG
#undef ATOM
#undef WNDCLASS
#undef GetModuleHandle
#undef GetProcAddress

#define TASK_BROKER 0x1235u
#define TASK_INSTANCE 0x4420u
#define TASK_WM_CLOSE 0x0010u

static struct {
    unsigned module, refs, opens, stops, releases, calls, destroyed;
    unsigned lifetime, fail_open, drop_app_ref, helper_window;
    unsigned fail_acquire, missing_turn, missing_entry, stop_fail, retire_calls;
    unsigned post_pending, consumed, stop_pending, yields, loop_dispatch, loop_limit;
    unsigned startup_window, mixed_loop;
    unsigned tasks, end_message, lost_calls, timer_started, timer_stopped;
    unsigned fail_timer;
    unsigned claim_on_exit, claim_attempted, claim_during_exit;
    unsigned long startup_serial, serial, posted[32], stopped;
    unsigned wake[32];
} task;

static void task_timer(void)
{
    unsigned calls = usb.calls, next = usb.next;
    hw.task_ticks++;
    hw.now += 20;
    rdcu_comd_tick(&d);
    check(usb.calls == calls && usb.next == next,
          "SYSTEM timer never runs the USB exchange");
}

static csv_handle csv_module(const char *name)
{
    return task.lifetime && !strcmp(name, "COMM") ? task.module : 0;
}

static int csv_driver_entry(csv_handle window, csv_dword id, csv_word action)
{
    if (action == RDCU_CSV_PROBE)
        return rdcu_comd_task_live(&d, window, id);
    if (action == RDCU_CSV_LOST) {
        task.lost_calls++;
        return rdcu_comd_task_lost(&d, window, id);
    }
    if (action & RDCU_CSV_ACK)
        return rdcu_comd_task_ack(&d, window, id, action & RDCU_CSV_WAKE_MAX);
    check(task.refs > 1, "service runs with a transient module reference");
    task.calls++;
    if (task.drop_app_ref)
        task.refs--;
    return rdcu_comd_task_turn(&d, window, id, action);
}

static csv_proc csv_entry(csv_handle module, const char *name)
{
    check((unsigned long)name == RDCU_CSV_ENTRY, "helper resolves the private ordinal");
    if ((module == task.module && !task.missing_entry) ||
        ((module == TASK_INSTANCE || (task.mixed_loop && module == TASK_INSTANCE + 1)) &&
         !task.missing_turn))
        return (csv_proc)csv_driver_entry;
    return NULL;
}

static int task_filename(csv_handle module, char *buffer, int len)
{
    const char path[] = "SYSTEM\\RDCUCOMM.DRV";

    check(module == task.module && len >= (int)sizeof(path), "loaded COMM supplies its pathname");
    memcpy(buffer, path, sizeof(path));
    return sizeof(path) - 1;
}

static csv_handle task_load(const char *path)
{
    check(task.lifetime && !strcmp(path, "SYSTEM\\RDCUCOMM.DRV"),
          "reference targets the loaded COMM module");
    if (task.fail_acquire)
        return 2;
    task.refs++;
    return TASK_INSTANCE + (task.mixed_loop && task.refs == 3);
}

static void task_free(csv_handle ref)
{
    int valid = ref == TASK_INSTANCE + (task.mixed_loop && task.refs == 3) && task.refs;

    check(valid, "helper releases the acquired instance handle");
    if (valid) {
        task.releases++;
        task.refs--;
    }
}

static int task_destroy_window(csv_handle window)
{
    if (window == TASK_BROKER) {
        check(window == broker, "helper destroys its own broker");
        (void)service_broker(window, WM_NCDESTROY, 0, 0);
    } else {
        check(window == task.helper_window, "helper destroys its own endpoint");
        (void)service_window(window, WM_NCDESTROY, 0, 0);
        task.destroyed++;
    }
    return 1;
}

static long task_default(csv_handle window, unsigned msg, unsigned arg, long value)
{
    (void)arg;
    (void)value;
    if (msg == TASK_WM_CLOSE)
        task_destroy_window(window);
    return 0;
}

static int task_post_null(csv_handle window, unsigned msg, unsigned arg, long value)
{
    check(window == TASK_BROKER && msg == WM_NULL && !arg && !value,
          "broker requests a task-side maintenance dispatch");
    return 1;
}

static csv_handle task_create(const char *class_name, const char *title,
                              unsigned long style, int x, int y, int w, int h,
                              csv_handle parent, csv_handle menu, csv_handle inst, void *data)
{
    (void)title; (void)style; (void)x; (void)y; (void)w; (void)h;
    (void)parent; (void)menu; (void)inst; (void)data;
    return !strcmp(class_name, RDCU_CSV_WINDOW) ? task.helper_window : TASK_BROKER;
}

static void task_deliver(unsigned long id, int stop)
{
    (void)service_window(task.helper_window, stop ? RDCU_CSV_STOP : RDCU_CSV_WAKE,
                         stop ? 0 : d.task_wake, (long)id);
}

static void task_yield(void *ctx)
{
    (void)ctx;
    check(!d.usb.busy && hw.enters == hw.leaves,
          "startup yields without reserving the DOS frame");
    task.yields++;
    if (task.startup_window && task.yields == 40) {
        /* Resume the other opener at the registration publication boundary. */
        (void)comd_task_finish_start(&d, task.startup_window, task.startup_serial);
        task.startup_window = 0;
    }
    if (task.stop_pending) {
        task.stop_pending = 0;
        task_deliver(task.stopped, 1);
    }
    service_maintain();
}

static unsigned task_open(void *ctx, unsigned long *id)
{
    unsigned window, tries;

    (void)ctx;
    task.opens++;
    check(hw.flags & 0x200, "helper starts with interrupts enabled");
    check(!d.usb.busy, "first opener claims without reserving the DOS frame");
    if (task.fail_open)
        return 0;
    if (!broker) {
        ending = 0;
        broker = TASK_BROKER;
        endpoint = task.helper_window;
    }
    for (tries = 0; tries < 3; tries++) {
        window = (unsigned)service_broker(broker, RDCU_CSV_CLAIM, task.module, 0);
        if (window) {
            *id = task.serial = (unsigned long)service_window(window, RDCU_CSV_SERIAL,
                                                               task.module, 0);
            return window;
        }
        task_yield(ctx);
    }
    return 0;
}

static int task_check(void *ctx, unsigned window, unsigned long id)
{
    (void)ctx;
    return (int)service_broker(TASK_BROKER, RDCU_CSV_CHECK, window, (long)id);
}

static int task_post(void *ctx, unsigned window, unsigned long id, unsigned wake, int stop)
{
    (void)ctx;
    check(window == task.helper_window && id, "helper post carries a window and a serial");
    if (stop) {
        check(!rdcu_comd_task_live(&d, window, id),
              "stop follows driver registration invalidation");
        task.stops++;
        if (task.stop_fail || window != endpoint)
            return 0;
        task.stop_pending = 1;
        task.stopped = id;
        return 1;
    }
    if (hw.task_post_fail || window != endpoint ||
        task.post_pending == sizeof(task.posted) / sizeof(task.posted[0]))
        return 0;
    task.wake[task.post_pending] = wake;
    task.posted[task.post_pending++] = id;
    return 1;
}

static void task_retire(void *ctx, unsigned window, unsigned long id)
{
    (void)ctx;
    task.retire_calls++;
    (void)service_broker(TASK_BROKER, RDCU_CSV_RETIRE, window, (long)id);
}

static void task_run_wake(void)
{
    unsigned n = task.consumed++;

    check(n < task.post_pending, "the helper takes a queued wake");
    if (n < task.post_pending)
        (void)service_window(task.helper_window, RDCU_CSV_WAKE,
                             task.wake[n], (long)task.posted[n]);
}

static int task_get_message(csv_msg *msg, csv_handle window, unsigned first, unsigned last)
{
    (void)window; (void)first; (void)last;
    if (task.loop_dispatch == task.loop_limit)
        return 0;
    if (task.fail_timer && !task.loop_dispatch) {
        msg->window = task.helper_window;
        msg->message = RDCU_CSV_WAKE;
        msg->word = task.wake[0];
        msg->value = (long)task.posted[0];
        return 1;
    }
    msg->window = TASK_BROKER;
    msg->message = task.end_message ? task.end_message : WM_NULL;
    msg->word = task.end_message == WM_TIMER ? RDCU_CSV_TIMER_ID : 1;
    msg->value = 0;
    return 1;
}

static long task_dispatch(const csv_msg *msg)
{
    long result;

    task.loop_dispatch++;
    check(task.loop_dispatch <= (task.yields + 1) * RDCU_CSV_BURST,
          "a continuously ready message queue yields within its burst bound");
    if (msg->window == task.helper_window)
        return service_window(msg->window, msg->message, msg->word, msg->value);
    result = service_broker(msg->window, msg->message, msg->word, msg->value);
    if (msg->message == WM_QUERYENDSESSION)
        check(result == 1, "the helper grants the end-session query");
    if (task.claim_on_exit && task.loop_dispatch == 2) {
        task.claim_attempted++;
        task.claim_during_exit = (unsigned)service_broker(
            msg->window, RDCU_CSV_CLAIM, task.module, 0);
    }
    if (msg->message == WM_TIMER && task.loop_dispatch == 1) {
        check(broker && endpoint, "helper remains available with another task present");
        task.tasks = 1;
    }
    return result;
}

static void task_loop_yield(void)
{
    task.yields++;
}

static unsigned task_count(void)
{
    return task.tasks;
}

static unsigned task_set_timer(csv_handle window, unsigned id, unsigned interval,
                               csv_proc callback)
{
    check(window == TASK_BROKER && id == RDCU_CSV_TIMER_ID &&
          interval == 500 && !callback, "helper starts its broker shutdown timer");
    task.timer_started++;
    return task.fail_timer ? 0 : id;
}

static int task_kill_timer(csv_handle window, unsigned id)
{
    check(window == TASK_BROKER && id == RDCU_CSV_TIMER_ID,
          "helper stops its broker shutdown timer");
    task.timer_stopped++;
    return 1;
}

static void task_host(void)
{
    task.lifetime = task.refs = 1;
    d.host.task_open = task_open;
    d.host.task_check = task_check;
    d.host.task_yield = task_yield;
    d.host.task_post = task_post;
    d.host.task_retire = task_retire;
    d.host.task_notify = 1;
    module_filename = task_filename;
    load_module = task_load;
    free_module = task_free;
    default_message = task_default;
    post = task_post_null;
    destroy = task_destroy_window;
    create = task_create;
    num_tasks = task_count;
    set_timer = task_set_timer;
    kill_timer = task_kill_timer;
}

static void task_reset(void)
{
    memset(&task, 0, sizeof(task));
    owner = instance = retiring = ending = 0;
    endpoint = broker = 0;
    serial = 0;
    task.tasks = 2;
    task.module = 0x4410;
    task.helper_window = 0x1234;
    task_host();
}

static struct {
    unsigned claims, launches, step;
    int finish_exit, fail_launch, end_before_serial;
} claim;

static csv_handle claim_module(const char *name)
{
    if (!strcmp(name, "KERNEL"))
        return TASK_INSTANCE + 2;
    if (!strcmp(name, "USER"))
        return TASK_INSTANCE + 3;
    return csv_module(name);
}

static csv_handle claim_find(const char *class_name, const char *title)
{
    return !title && !strcmp(class_name, RDCU_CSV_BROKER) ? broker : 0;
}

static long claim_send(csv_handle window, unsigned message, unsigned arg, long value)
{
    if (message == RDCU_CSV_CLAIM) {
        claim.claims++;
        return service_broker(window, message, arg, value);
    }
    if (message == RDCU_CSV_SERIAL && claim.end_before_serial) {
        claim.end_before_serial = 0;
        (void)service_broker(broker, WM_ENDSESSION, 1, 0);
    }
    return service_window(window, message, arg, value);
}

static unsigned claim_exec(const char *path, unsigned show)
{
    check(!strcmp(path, "SYSTEM\\RDCUCSV.EXE") && show == SW_HIDE &&
          !broker && !endpoint, "replacement launches beside COMM after teardown");
    claim.launches++;
    if (claim.fail_launch)
        return 2;
    broker = TASK_BROKER;
    endpoint = task.helper_window;
    ending = 0;
    return 33;
}

static void claim_yield(void)
{
    task.yields++;
    hw.now += claim.step;
    if (ending && broker && claim.finish_exit)
        service_loop(task_get_message, task_dispatch, task_loop_yield);
}

static unsigned long host_now(void *ctx)
{
    (void)ctx;
    return hw.now;
}

static csv_proc claim_entry(csv_handle module, const char *name)
{
    if (module == claim_module("USER")) {
        if (!strcmp(name, "FindWindow"))
            return (csv_proc)claim_find;
        if (!strcmp(name, "SendMessage"))
            return (csv_proc)claim_send;
        if (!strcmp(name, "PostMessage"))
            return (csv_proc)task_post_null;
    }
    if (module == claim_module("KERNEL")) {
        if (!strcmp(name, "GetModuleFileName"))
            return (csv_proc)task_filename;
        if (!strcmp(name, "WinExec"))
            return (csv_proc)claim_exec;
        if (!strcmp(name, "Yield"))
            return (csv_proc)claim_yield;
    }
    return 0;
}

static void task_claim_during_shutdown(void)
{
    static const struct usb_reply steps[] = { TAKE, STAGE, OPEN_ACK, RELEASE };
    unsigned mode;
    int result;

    for (mode = 0; mode < 6; mode++) {
        usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
        dcb.ByteSize = 8;
        dcb.StopBits = dcb.Parity = 0;
        dcb.fBinary = 1;
        task_reset();
        memset(&claim, 0, sizeof(claim));
        claim.finish_exit = mode < 2 || mode == 4;
        claim.fail_launch = mode == 1;
        claim.step = mode == 3 ? 0 : RDCU_CSV_WAIT_MS / 4;
        d.host.task_open = host_task_open;
        post_message = 0;
        broker = TASK_BROKER;
        endpoint = task.helper_window;
        claim.end_before_serial = mode == 4;
        if (mode == 5) {
            owner = task.module;
            serial = 1;
            (void)service_broker(broker, RDCU_CSV_RETIRE, endpoint, serial);
            check(retiring, "retire the claimed endpoint before retrying open");
        } else if (!claim.end_before_serial)
            (void)service_broker(broker, WM_ENDSESSION, 1, 0);
        watch_open_trace();
        result = rdcu_comd_inicom(&d, 0, &dcb);
        expect_open_traces(mode == 0 ? "n" : mode == 4 ? "" : "nG");
        if (!mode || mode == 4) {
            check(!result && claim.claims == 2 && claim.launches == 1 &&
                  task.destroyed == 1 && d.task_window == endpoint && d.task_serial,
                  mode == 4 ? "a zero SERIAL after CLAIM retries with a new broker" :
                              "a rejected claim succeeds after restarting the exiting helper");
            if (!result)
                (void)rdcu_comd_trmcom(&d, 0);
        } else {
            check(result == IE(HARDWARE) && !usb.next && !d.task_window &&
                  !d.task_starting, "an unavailable helper leaves the open cleanly refused");
            if (mode == 1)
                check(claim.claims == 1 && claim.launches == 1 && task.yields == 1,
                      "a failed helper relaunch ends the retry");
            else
                check(!claim.launches && task.yields == (mode == 3 ? RDCU_CSV_YIELDS : 4),
                      "a stuck ending helper reaches the existing open bound");
        }
        locked();
    }
}

static void usb_task_session(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, TAKE, STAGE, OPEN_ACK,
        OPEN_ACK, OPEN_ACK, OPEN_ACK, OPEN_ACK,
        OPEN_ACK, OPEN_ACK, OPEN_ACK, RELEASE, OPEN_ACK, RELEASE,
        TAKE, STAGE, OPEN_ACK, OPEN_ACK, RELEASE
    };
    unsigned mode, before;
    unsigned long old;
    char byte;
    struct rdcu_cq *q = &d.uart[0].cq;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        usb_script(mode, steps, sizeof(steps) / sizeof(steps[0]));
        dcb.ByteSize = 8;
        dcb.StopBits = dcb.Parity = 0;
        dcb.fBinary = 1;
        task_reset();
        task.fail_open = 1;
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) && !usb.next,
              "USB open requires a registered helper before TAKE");
        task.fail_open = 0;
        check(queues(0, 8) == 0 && rdcu_comd_inicom(&d, 0, &dcb) == 0,
              "first opener establishes the independent endpoint");
        usb_enable_slot_tokens();
        check(queues(1, 8) == 0 && rdcu_comd_inicom(&d, 1, &dcb) == 0 &&
              task.opens == 2 && task.refs == 1,
              "two open ports share one registration without pinning COMM");
        old = task.serial;
        check(rdcu_comd_enable(&d, 0, 0x4110, 1, 0),
              "USB notification registration succeeds");
        (void)rdcu_comd_cevt(&d, 0, RDCU_CQ_EV_RXCHAR);
        rdcu_cq_tx(q, 'A');
        rdcu_cq_tx(q, 'B');
        usb.data_spans = 1;
        usb.per_port_replies = 1;
        usb.task_movement[0][0].taken = 1;
        usb.task_movement[0][0].returned = 1;
        usb.task_movement[0][0].pairs[0] = 'a';
        usb.task_movement[1][0].returned = 1;
        usb.task_movement[1][0].pairs[0] = 'b';
        usb.task_movement[0][1].taken = 1;
        usb.task_movement[0][1].returned = 1;
        usb.task_movement[0][1].pairs[0] = 'c';
        hw.task_post_fail = 1;
        task_timer();
        check(!task.post_pending && !d.task_posted && usb.next == 6,
              "failed service post releases its wake latch");
        hw.task_post_fail = 0;
        task_timer();
        task_timer();
        check(task.post_pending == 1 && usb.next == 6,
              "delayed service post is coalesced without running inline");
        hw.notice_fail = 1;
        hw.task_probe = 1;
        task_run_wake();
        check(hw.task_probe == 6, "SYSTEM callback visits each reservation boundary");
        hw.task_probe = 0;
        check(usb.next == 8 && q->rxcount == 1 && d.uart[1].cq.rxcount == 1,
              "a busy port cannot starve a second port in the same turn");
        check(task.refs == 1 && task.releases == 1 && task.post_pending == 2,
              "progress with more work posts once and releases the reference");
        check(hw.notices == 1 && q->due,
              "failed WM_COMMNOTIFY keeps its causes armed");
        hw.notice_fail = 0;
        task_timer();
        check(hw.notices == 2 && hw.id == 0 && hw.window == 0x4110 &&
              hw.cause == (RDCU_CQ_CN_RECEIVE | RDCU_CQ_CN_EVENT) && !q->due,
              "timer retries receive and event causes for the same window");
        rdcu_cq_cevtget(q, RDCU_CQ_EV_RXCHAR);
        check(rdcu_cq_read_queued(q, &byte, 1) == 1 && byte == 'a',
              "draining the receive queue rearms notification");
        task_run_wake();
        check(usb.turn_slot[6] == 3 && usb.turn_slot[7] == 2 &&
              usb.turn_slot[8] == 2 && usb.turn_slot[9] == 3,
              "USB service rotates the first port on successive turns");
        task_timer();
        check(usb.next == 10 && q->rxcount == 1 && hw.notices == 3 &&
              hw.cause == (RDCU_CQ_CN_RECEIVE | RDCU_CQ_CN_EVENT | RDCU_CQ_CN_TRANSMIT),
              "drained RX and TX post newly armed causes in the next round");

        /* Pending messages carry no reference. Retiring a port removes
           its bit even if the delayed message already sits in USER. */
        check(queues(0, 8) == 0, "SETQUE replaces queues with a delayed wake");
        task_run_wake();
        check(usb.next == 11, "delayed service skips replaced USER queues");
        task_timer();
        task_run_wake();
        check(usb.next == 13, "new service turn uses replacement USER queues");
        check(rdcu_comd_trmcom(&d, 0) == 0 && task.stops == 0,
              "first opener exit leaves the other port's service registered");
        task_timer();
        task_run_wake();
        check(usb.next == 15 && d.uart[1].open && task.refs == 1,
              "the helper serves the second port after first opener exit");
        check(rdcu_comd_trmcom(&d, 1) == 0 && task.stops == 1 && task.refs == 1,
              "last close retires a registration and keeps no reference");
        host = d.host;
        rdcu_comd_shutdown(&d, 0);
        task.lifetime = 0;
        task_deliver(old, 0);
        check(task.releases >= 4 && task.refs == 1,
              "old service never loads an unloaded module");

        /* Reload with the same module and window handles. The helper's
           serial is session-wide, so neither old message qualifies. */
        rdcu_comd_init(&d, &host);
        d.usb.root_psp = usb.root;
        task_host();
        check(queues(0, 8) == 0 && rdcu_comd_inicom(&d, 0, &dcb) == 0 &&
              task.serial != old, "reload obtains a fresh serial on reused handles");
        before = task.calls;
        task_timer();
        task_deliver(old, 0);
        check(!rdcu_comd_task_turn(&d, task.helper_window, old, d.task_wake) &&
              task.calls == before && usb.next == 19,
              "stale service is refused by both helper and driver after reload");
        before = task.destroyed;
        task_deliver(old, 1);
        service_maintain();
        check(task.destroyed == before, "stale stop cannot destroy the new registration");
        task.drop_app_ref = 1;
        task_run_wake();
        check(!task.refs && usb.next == 20,
              "helper releases the final reference through FreeLibrary");
        rdcu_comd_shutdown(&d, 0);
        task.lifetime = 0;
        check(usb.next == 21 && task.stopped == task.serial,
              "ordinary unload cleans up and queues a matching stop");
        task_yield(NULL);
        check(task.destroyed == before + 1, "matching delayed stop tears down its window");
        check(hw.task_ticks >= 10, "timer was injected throughout the reservation");
        locked();
    }
}

static unsigned lpt_call_busy, lpt_at_close;
static unsigned lpt_polls[3], lpt_writes[3], lpt_in_timer, lpt_close_usb, lpt_nested;
static unsigned lpt_write_ms[3];

static int shared_printer(void *ctx, unsigned fn, unsigned byte, unsigned dx,
                          const unsigned long *deadline)
{
    unsigned flags;
    int admitted;

    (void)ctx;
    check(!lpt_in_timer && (hw.flags & 0x200),
          "SYSTEM timer never runs the printer BIOS");
    flags = comd_enter(&d);
    admitted = rdcu_comd_printer_admit(&d, flags, dx, deadline);
    comd_leave(&d, flags);
    if (!admitted)
        return RDCU_COMD_BIOS_SKIPPED;
    if (lpt_close_usb && fn == 2) {
        lpt_close_usb = 0;
        check(rdcu_comd_trmcom(&d, 0) == 0, "USB closes during a printer open");
    }
    if (lpt_call_busy && fn == 2)
        return 0x10;
    if (dx < 3) {
        if (fn == 2) {
            lpt_polls[dx]++;
            if (task.mixed_loop && dx == 0 && lpt_polls[dx] <= RDCU_CSV_BURST + 1)
                return 0x10;
        }
        if (fn == 0) {
            if (lpt_nested && dx == 0 && d.task_running) {
                unsigned releases = task.releases, next = usb.next;

                lpt_nested = 0;
                (void)service_window(endpoint, RDCU_CSV_WAKE, d.task_wake - 1, (long)task.serial);
                check(task.refs == 2 && task.releases == releases + 1 && usb.next == next,
                      "a nested stale wake releases only its own module reference");
            }
            check((d.task_running || lpt_at_close) && byte == 'A' + dx + lpt_writes[dx],
                  "the shared wake writes the next byte on each LPT port");
            lpt_writes[dx]++;
            hw.now += lpt_write_ms[dx];
        }
    }
    return 0x90;
}

static int mixed_get_message(csv_msg *msg, csv_handle window, unsigned first, unsigned last)
{
    unsigned n = task.consumed;

    (void)window; (void)first; (void)last;
    if (task.loop_dispatch == task.loop_limit) {
        int drained = usb.next == 16 && !d.uart[0].cq.txcount && !d.uart[1].cq.txcount &&
                      !d.lpt[0].cq.txcount && !d.lpt[1].cq.txcount;

        check(task.yields == 1 && drained,
              "the fifth mixed wake follows the yield and drains all four queues");
        if (!drained)
            return 0;
        /* Switch to the caller for its closes while the helper waits. */
        check(!rdcu_comd_trmcom(&d, 0) && !rdcu_comd_trmcom(&d, 1) && !task.stops,
              "last USB close keeps the printer registration");
        check(!rdcu_comd_trmcom(&d, RDCU_COMD_LPT_FIRST) && !task.stops &&
              !rdcu_comd_trmcom(&d, RDCU_COMD_LPT_FIRST + 1) && task.stops == 1,
              "last printer close retires the shared registration");
        return 0;
    }
    check(n < task.post_pending && d.task_posted,
          "USB progress keeps mixed service wakes queued without the timer");
    if (n >= task.post_pending || !d.task_posted)
        return 0;
    task.consumed++;
    msg->window = endpoint;
    msg->message = RDCU_CSV_WAKE;
    msg->word = task.wake[n];
    msg->value = (long)task.posted[n];
    return 1;
}

static long mixed_dispatch(const csv_msg *msg)
{
    unsigned earlier = usb.next, turn = task.loop_dispatch++;
    unsigned first = turn == 1 ? 2 : 3;
    long result = service_window(msg->window, msg->message, msg->word, msg->value);

    check(task.yields == turn / RDCU_CSV_BURST, "mixed service yields between bursts");
    check(usb.next == earlier + 2 && usb.turn_slot[earlier] == first &&
          usb.turn_slot[earlier + 1] == 5 - first,
          "each mixed wake serves USB in rotating order");
    check(lpt_polls[0] == turn + 2 &&
          lpt_writes[0] == (turn < RDCU_CSV_BURST ? 0 : 4) &&
          lpt_polls[1] == 2 && lpt_writes[1] == 4,
          "mixed service drains ready printer queues and leaves busy bytes for a later wake");
    return result;
}

static void mixed_yield(void)
{
    check(task.loop_dispatch == RDCU_CSV_BURST && d.task_posted &&
          usb.next == 14 && !lpt_writes[0] && lpt_writes[1] == 4,
          "the fourth mixed wake yields with USB and LPT work still queued");
    task_loop_yield();
}

/* A caller's own wait passes time. */
static void leave_ticking(void *ctx, unsigned flags)
{
    leave_host(ctx, flags);
    hw.now++;
}

static void shared_printer_wake(int pending_usb)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, TAKE, STAGE, OPEN_ACK,
        OPEN_ACK, OPEN_ACK, OPEN_ACK, OPEN_ACK, OPEN_ACK,
        OPEN_ACK, OPEN_ACK, OPEN_ACK, OPEN_ACK, OPEN_ACK, RELEASE, RELEASE
    };
    struct rdcu_comd_queues printer_queues;
    unsigned i, j;
    char printer_rx[2][8], printer_tx[2][8];

    usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
    task_reset();
    task.mixed_loop = lpt_nested = 1;
    memset(lpt_polls, 0, sizeof(lpt_polls));
    memset(lpt_writes, 0, sizeof(lpt_writes));
    d.host.printer_bios = shared_printer;
    d.host.task_printer = rdcu_comd_printer_turn;
    usb.data_spans = 1;
    printer_queues.rxsize = printer_queues.txsize = 8;
    for (i = 0; i < 2; i++) {
        printer_queues.rx = printer_rx[i];
        printer_queues.tx = printer_tx[i];
        check(rdcu_comd_setque(&d, RDCU_COMD_LPT_FIRST + i, &printer_queues) == 0 &&
              rdcu_comd_inicom(&d, RDCU_COMD_LPT_FIRST + i, &dcb) == 0,
              "LPT opens on the common registration");
        if (!pending_usb)
            for (j = 0; j < 4; j++)
                rdcu_cq_tx(&d.lpt[i].cq, 'A' + i + j);
    }
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "USB joins the printer registration");
    usb_enable_slot_tokens();
    check(queues(1, 8) == 0 && rdcu_comd_inicom(&d, 1, &dcb) == 0,
          "second USB port joins the printer registration");
    check(task.opens == 1, "LPT and USB use one helper claim");
    for (i = 0; i < 2; i++)
        for (j = 0; j < 5; j++)
            rdcu_cq_tx(&d.uart[i].cq, 'a' + j);
    for (i = 6; i < 16; i++)
        usb.movement[i].taken = 1;

    lpt_in_timer = 1;
    task_timer();
    task_timer();
    lpt_in_timer = 0;
    if (pending_usb) {
        check(task.post_pending == 1 && d.task_posted &&
              !(d.task_mask >> COMD_USB_MAX_COM),
              "the timer posts its first wake for USB alone");
        lpt_call_busy = 1;
        d.host.leave = leave_ticking;
        check(rdcu_comd_write(&d, RDCU_COMD_LPT_FIRST, "ABCD", 4) == 4 &&
              rdcu_comd_write(&d, RDCU_COMD_LPT_FIRST + 1, "BCDE", 4) == 4 &&
              (d.task_mask >> COMD_USB_MAX_COM) == 3,
              "WriteComm adds both busy printers to the pending USB wake");
        lpt_call_busy = 0;
        d.host.leave = leave_host;
    }
    check(task.post_pending == 1 && usb.next == 6 &&
          lpt_polls[0] == 1 && lpt_polls[1] == 1,
          "one SYSTEM wake covers USB and LPT without polling BIOS");
    task.loop_limit = 5;
    service_loop(mixed_get_message, mixed_dispatch, mixed_yield);
    check(task.loop_dispatch == 5 && usb.next == 18,
          "the mixed loop dispatches all five wakes and closes both USB ports");
    check(!lpt_nested && task.refs == 1 && task.releases == 6,
          "the outer module reference is released after nested printer dispatch");
    locked();
}

static void shared_printer_budget(int short_timeout)
{
    struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, OPEN_ACK, OPEN_ACK, OPEN_ACK, RELEASE
    };
    struct rdcu_comd_queues q;
    struct rdcu_cq_dcb printer_dcb;
    char input[3][8], output[3][8];
    unsigned i;

    if (short_timeout) {
        steps[3].elapsed = 55;
        steps[4] = steps[6];
    }

    usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
    task_reset();
    memset(lpt_polls, 0, sizeof(lpt_polls));
    memset(lpt_writes, 0, sizeof(lpt_writes));
    d.host.printer_bios = shared_printer;
    d.host.task_printer = rdcu_comd_printer_turn;
    usb.data_spans = 1;
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "USB opens beside three ready printers");
    printer_dcb = dcb;
    if (short_timeout)
        printer_dcb.CtsTimeout = 50;
    q.rxsize = q.txsize = sizeof(input[0]);
    for (i = 0; i < 3; i++) {
        q.rx = input[i];
        q.tx = output[i];
        check(rdcu_comd_setque(&d, RDCU_COMD_LPT_FIRST + i, &q) == 0 &&
              rdcu_comd_inicom(&d, RDCU_COMD_LPT_FIRST + i, &printer_dcb) == 0,
              "each ready printer joins the USB helper");
        rdcu_cq_tx(&d.lpt[i].cq, 'A' + i);
        if (!short_timeout)
            rdcu_cq_tx(&d.lpt[i].cq, 'B' + i);
        lpt_write_ms[i] = !short_timeout || i == 0 ? 55 : 0;
    }
    for (i = 0; i < (short_timeout ? 1u : 3u); i++) {
        rdcu_cq_tx(&d.uart[0].cq, 'a' + i);
        usb.movement[3 + i].taken = 1;
    }
    task_timer();
    if (short_timeout) {
        unsigned long start = hw.now;

        task_run_wake();
        check(usb.next == 4 && hw.now - start >= 55,
              "USB service crosses a BIOS tick before the printer phase");
        for (i = 0; i < 3; i++) {
            check(lpt_writes[i] == 1 && !d.lpt[i].cq.txcount,
                  "each ready printer writes on the wake after USB crosses a tick");
            check(!(rdcu_comd_stacom(&d, RDCU_COMD_LPT_FIRST + i, 0) & COMD_CE_PTO),
                  "each ready printer reports no CE_PTO after USB crosses a tick");
        }
    } else {
        for (i = 0; i < 3; i++) {
            unsigned long start = hw.now;

            if (!d.task_posted)
                break;
            task_run_wake();
            check(hw.now - start == 110, "three ready printers share two BIOS ticks per helper turn");
            check(usb.next == 4 + i, "each printer continuation serves USB");
            check(lpt_writes[i] == 2, "the continuation drains the next ready printer");
        }
        check(i == 3 && lpt_writes[2] == 2, "all three printer queues drain on consecutive wakes");
    }
    memset(lpt_write_ms, 0, sizeof(lpt_write_ms));
    check(rdcu_comd_trmcom(&d, 0) == 0, "USB closes after the printer continuations");
    locked();
}

static unsigned lpt_overlap;

static void lpt_open_yield(void *ctx, unsigned flags)
{
    leave_host(ctx, flags);
    if (flags && lpt_overlap && d.task_window && !d.task_starting) {
        lpt_overlap = 0;
        task_yield(ctx);
        check(rdcu_comd_inicom(&d, RDCU_COMD_LPT_FIRST + 1, &dcb) == 0,
              "second printer opens while the first yields after its claim");
    }
}

static void printer_open_overlap(void)
{
    struct rdcu_comd_queues q;
    char input[2][8], output[2][8];
    unsigned id;

    usb_script(RDCU_COMD_STANDARD, NULL, 0);
    task_reset();
    d.host.printer_bios = shared_printer;
    d.host.task_printer = rdcu_comd_printer_turn;
    q.rxsize = q.txsize = sizeof(input[0]);
    for (id = 0; id < 2; id++) {
        q.rx = input[id];
        q.tx = output[id];
        check(!rdcu_comd_setque(&d, RDCU_COMD_LPT_FIRST + id, &q),
              "install queues for overlapping printer opens");
    }
    lpt_overlap = 1;
    d.host.leave = lpt_open_yield;
    check(!rdcu_comd_inicom(&d, RDCU_COMD_LPT_FIRST, &dcb) &&
          !lpt_overlap && d.lpt[0].open && d.lpt[1].open && task.opens == 1,
          "both overlapping printer opens share the claim");
    d.host.leave = leave_host;
    (void)rdcu_comd_trmcom(&d, RDCU_COMD_LPT_FIRST);
    (void)rdcu_comd_trmcom(&d, RDCU_COMD_LPT_FIRST + 1);
    locked();
}

static void printer_open_during_usb_close(void)
{
    static const struct usb_reply steps[] = {TAKE, STAGE, OPEN_ACK, RELEASE};
    char input[8], output[8];
    struct rdcu_comd_queues printer_queues;

    usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
    task_reset();
    d.host.printer_bios = shared_printer;
    d.host.task_printer = rdcu_comd_printer_turn;
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "USB establishes the helper first");
    printer_queues.rx = input;
    printer_queues.tx = output;
    printer_queues.rxsize = printer_queues.txsize = sizeof(input);
    check(rdcu_comd_setque(&d, RDCU_COMD_LPT_FIRST, &printer_queues) == 0,
          "printer queues are installed before the overlapping open");
    lpt_close_usb = 1;
    check(rdcu_comd_inicom(&d, RDCU_COMD_LPT_FIRST, &dcb) == 0 &&
          !lpt_close_usb && usb.next == 4, "printer open completes across the last USB close");
    check(d.task_window == task.helper_window && !task.stops,
          "an opening printer keeps the helper through the last USB close");
    check(rdcu_comd_trmcom(&d, RDCU_COMD_LPT_FIRST) == 0 && task.stops == 1,
          "the overlapping printer open leaves one final stop");
    locked();
}

static void printer_endpoint_lost(void)
{
    const unsigned lpt = RDCU_COMD_LPT_FIRST;
    struct rdcu_comd_queues printer_queues;
    char input[2][8], output[2][8];
    unsigned i, old_wake;
    unsigned long old;

    usb_script(RDCU_COMD_REAL, NULL, 0);
    task_reset();
    memset(lpt_polls, 0, sizeof(lpt_polls));
    memset(lpt_writes, 0, sizeof(lpt_writes));
    d.host.printer_bios = shared_printer;
    d.host.task_printer = rdcu_comd_printer_turn;
    printer_queues.rxsize = printer_queues.txsize = sizeof(input[0]);
    for (i = 0; i < 2; i++) {
        printer_queues.rx = input[i];
        printer_queues.tx = output[i];
        check(!rdcu_comd_setque(&d, lpt + i, &printer_queues), "printer queues are installed");
    }
    check(!rdcu_comd_inicom(&d, lpt, &dcb), "first printer opens before endpoint loss");
    rdcu_cq_tx(&d.lpt[0].cq, 'A');
    task_timer();
    old = d.task_serial;
    old_wake = d.task_wake;
    (void)service_window(endpoint, TASK_WM_CLOSE, 0, 0);
    check(!d.task_window && !d.task_posted && (rdcu_comd_stacom(&d, lpt, NULL) & ERROR(MODE)),
          "endpoint loss marks the open printer failed and retires its pending wake");

    task.fail_open = 1;
    check(rdcu_comd_inicom(&d, lpt + 1, &dcb) == IE(HARDWARE),
          "a replacement helper claim can fail");
    check(rdcu_comd_write(&d, lpt, "XY", 2) == 0 &&
          rdcu_comd_sndcom(&d, lpt, 'X') == ERROR(MODE) &&
          rdcu_comd_ctx(&d, lpt, 'Y') == 0x4000 &&
          (rdcu_comd_stacom(&d, lpt, NULL) & ERROR(MODE)) &&
          d.lpt[0].cq.txcount == 1 && !d.lpt[0].cq.txim && !lpt_writes[0],
          "all output entries refuse the failed printer without consuming queued data");

    task.fail_open = 0;
    check(!rdcu_comd_inicom(&d, lpt + 1, &dcb) && d.task_serial != old &&
          d.task_window == task.helper_window, "a second printer claims the reused HWND");
    rdcu_cq_tx(&d.lpt[1].cq, 'B');
    task_timer();
    (void)service_window(endpoint, RDCU_CSV_WAKE, old_wake, (long)old);
    (void)service_window(endpoint, RDCU_CSV_STOP, 0, (long)old);
    service_maintain();
    check(d.task_posted && endpoint == task.helper_window && !retiring && !lpt_writes[1],
          "an old wake and stop leave the replacement printer registration live");
    task.consumed = 1;
    task_run_wake();
    check(!lpt_writes[0] && lpt_writes[1] == 1 &&
          rdcu_comd_write(&d, lpt, "X", 1) == 0,
          "the failed printer stays failed while the new printer drains");
    check(!rdcu_comd_trmcom(&d, lpt + 1) && task.stops == 1,
          "the last live printer closes and retires the new claim");
    lpt_at_close = 1;
    check(rdcu_comd_trmcom(&d, lpt) == 0 && task.stops == 1 && lpt_writes[0] == 1,
          "a close prints what a lost helper left queued");
    lpt_at_close = 0;
    locked();
}

static void task_endpoint_recovery(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, TAKE, STAGE, OPEN_ACK,
        OPEN_ACK, OPEN_ACK, OPEN_ACK, OPEN_ACK, RELEASE, RELEASE
    };
    unsigned long old;
    unsigned old_wake;

    usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
    task_reset();
    usb.data_spans = 1;
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open with a live service endpoint");
    task_timer();
    old = d.task_serial;
    old_wake = d.task_wake;
    (void)service_window(endpoint, TASK_WM_CLOSE, 0, 0);
    check(!d.task_window && !d.task_posted && d.uart[0].open,
          "endpoint destruction invalidates its pending wake and retains opens");
    usb_enable_slot_tokens();
    check(queues(1, 8) == 0 && rdcu_comd_inicom(&d, 1, &dcb) == 0 &&
          d.task_serial != old && d.task_window == task.helper_window,
          "next open replaces the lost endpoint even on a reused HWND");
    task_timer();
    (void)service_window(endpoint, RDCU_CSV_WAKE, old_wake, (long)old);
    check(d.task_posted && usb.next == 6,
          "old wake cannot consume the new endpoint's pending wake");
    task.consumed = 1;
    task_run_wake();
    check(usb.next == 8 && d.uart[0].open && d.uart[1].open,
          "replacement endpoint restores service to both opens");

    task_timer();
    task.loop_limit = RDCU_CSV_BURST * 2 + 1;
    task.yields = 0;
    service_loop(task_get_message, task_dispatch, task_loop_yield);
    check(task.yields == 2 && task.loop_dispatch == task.loop_limit,
          "helper explicitly yields for each full burst");
    check(!broker && !endpoint && !d.task_posted && !d.task_window,
          "GetMessage exit invalidates a pending registration and destroys the broker");
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(OPEN) && d.task_window,
          "open after helper exit restarts service even for an already open port");
    task_timer();
    task.consumed = 3;
    task_run_wake();
    check(usb.next == 10, "restarted helper serves both existing opens");
    check(!rdcu_comd_trmcom(&d, 0) && !rdcu_comd_trmcom(&d, 1),
          "existing opens close after helper restart");
    locked();
}

static void task_session_end(void)
{
    static const unsigned messages[] = { WM_TIMER, WM_ENDSESSION, WM_ENDSESSION };
    static const struct usb_reply steps[] = { TAKE, STAGE, OPEN_ACK, OPEN_ACK };
    unsigned i;

    for (i = 0; i < sizeof(messages) / sizeof(messages[0]); i++) {
        usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
        task_reset();
        check(!rdcu_comd_inicom(&d, 0, &dcb), "open a port before the session ends");
        check(service_broker(broker, WM_QUERYENDSESSION, 0, 0) == 1 &&
              service_broker(broker, WM_ENDSESSION, 0, 0) == 0 &&
              service_window(endpoint, RDCU_CSV_SERIAL, owner, 0) == (long)d.task_serial,
              "a canceled end-session keeps the existing registration available");
        usb.data_spans = 1;
        task_timer();
        check(task.post_pending == 1, "a canceled end-session lets an existing port post a wake");
        task.fail_timer = i == 2;
        if (!task.fail_timer) {
            task_run_wake();
            check(usb.next == 4 && !d.task_posted,
                  "the helper handles the wake after shutdown cancellation");
        }
        task.end_message = messages[i];
        task.loop_limit = 4;
        service_loop(task_get_message, task_dispatch, task_loop_yield);
        if (task.fail_timer)
            check(task.loop_dispatch == 2 && usb.next == 4,
                  "helper with no timer serves a wake and ends on true WM_ENDSESSION");
        else
            check(task.loop_dispatch == (messages[i] == WM_TIMER ? 2 : 1),
                  "last task or session message ends the helper loop");
        check(!broker && !endpoint && !owner && !d.task_window &&
              task.destroyed == 1 && task.lost_calls == 1 &&
              task.timer_started == 1 && task.timer_stopped == !task.fail_timer,
              "helper reports loss once and releases both windows and the timer");
        locked();
    }

    task_reset();
    broker = TASK_BROKER;
    endpoint = task.helper_window;
    task.end_message = WM_TIMER;
    task.claim_on_exit = 1;
    task.loop_limit = 4;
    service_loop(task_get_message, task_dispatch, task_loop_yield);
    check(task.claim_attempted == 1 && !task.claim_during_exit && !serial &&
          !broker && !endpoint, "a claim during shutdown cannot take the endpoint");
    locked();
}

static int task_check_with_lost(void *ctx, unsigned window, unsigned long id)
{
    int live = task_check(ctx, window, id);

    check(live, "broker answers CHECK before delivering LOST");
    (void)service_window(window, TASK_WM_CLOSE, 0, 0);
    return live;
}

static void task_lost_during_check(void)
{
    unsigned long first;

    usb_script(RDCU_COMD_STANDARD, NULL, 0);
    task_reset();
    check(comd_task_start(&d), "claim before the CHECK and LOST race");
    first = d.task_serial;
    d.host.task_check = task_check_with_lost;
    check(comd_task_start(&d) && task.opens == 2 && d.task_serial != first,
          "LOST during CHECK forces a fresh helper claim");
    comd_task_stop(&d, RDCU_CSV_STOP_CLOSE);
    locked();
}

static void task_endpoint_unavailable(void)
{
    static const struct usb_reply steps[] = { TAKE, STAGE, OPEN_ACK, RELEASE };

    usb_script(RDCU_COMD_REAL, steps, sizeof(steps) / sizeof(steps[0]));
    task_reset();
    check(!rdcu_comd_inicom(&d, 0, &dcb), "open before helper restart failure");
    (void)service_window(endpoint, TASK_WM_CLOSE, 0, 0);
    task.fail_open = 1;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
          (rdcu_comd_stacom(&d, 0, NULL) & ERROR(MODE)) && d.uart[0].usb_ended,
          "unavailable replacement fails the existing open with CE_MODE");
    check(!rdcu_comd_trmcom(&d, 0) && usb.next == 4,
          "ended open retains the token for close cleanup");
    locked();
}

static void task_start_and_stop(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, TAKE, STAGE, OPEN_ACK, RELEASE, RELEASE
    };
    unsigned reason, missing;

    usb_script(RDCU_COMD_REAL, steps, sizeof(steps) / sizeof(steps[0]));
    task_reset();
    usb_enable_slot_tokens();
    check(queues(1, 8) == 0, "the second opener supplies its own USER queues");
    d.task_starting = 1;
    task.startup_window = task_open(NULL, &task.startup_serial);
    check(rdcu_comd_inicom(&d, 1, &dcb) == 0 && task.yields == 40 &&
          task.opens == 1 && d.task_serial == task.startup_serial,
          "competing opener waits for the first claim beyond 32 yields");
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0 && task.opens == 1 &&
          usb.turn_slot[0] == 2 && usb.turn_slot[3] == 3 &&
          d.uart[0].open && d.uart[1].open,
          "both openers use one broker claim and distinct staging exchanges");
    check(!rdcu_comd_trmcom(&d, 0) && !task.stops,
          "closing the first opener keeps the other's registration");
    task.stop_fail = 1;
    check(!rdcu_comd_trmcom(&d, 1) && task.retire_calls == 1 && retiring,
          "last close retires its matching claim when STOP cannot be queued");
    service_maintain();
    check(!owner && !retiring, "failed STOP fallback releases the actual broker claim");
    locked();

    for (reason = 0; reason <= 1; reason++) {
        for (missing = 0; missing <= 1; missing++) {
            usb_setup(RDCU_COMD_REAL);
            task_reset();
            check(comd_task_start(&d), "register endpoint before testing WEP");
            task.stop_fail = !missing;
            if (missing)
                endpoint = 0;
            rdcu_comd_shutdown(&d, reason);
            check(!d.task_window && !task.retire_calls && task.stops == !reason,
                  "WEP never calls synchronous stop and system exit skips USER");
            task.lifetime = 0;
            if (missing) {
                /* The lost window cannot receive queued messages. */
                (void)service_window(task.helper_window, WM_NCDESTROY, 0, 0);
                broker = 0;
            } else {
                service_maintain();
                check(!owner, "helper retires an unloaded orphan in task context");
            }
            locked();
        }
    }
}

static void task_notification_rearm(void)
{
    struct rdcu_comd_port *p;
    struct rdcu_serxfer reply;
    char byte;

    usb_setup(RDCU_COMD_STANDARD);
    task_reset();
    check(queues(0, 8) == 0, "create queues for notification rearming");
    p = &d.uart[0];
    p->open = p->usb_opened = 1;
    p->window = 0x4110;
    p->cq.dcb.fBinary = 1;
    p->cq.rxm = 0xff;
    rdcu_cq_enable(&p->cq, 1, 1, 2);
    check(rdcu_cq_rx_pair(&p->cq, 'a', 0) == 1, "receive fixture queues a byte");
    hw.notice_fail = 1;
    comd_timer_notify_port(&d, p, 0);
    check(hw.notices == 1 && hw.cause == RDCU_CQ_CN_RECEIVE &&
          rdcu_cq_read_queued(&p->cq, &byte, 1) == 1 && byte == 'a',
          "failed receive post precedes draining the actual byte");
    hw.notice_fail = 0;
    comd_timer_notify_port(&d, p, 0);
    check(hw.notices == 1, "drained receive cancels its failed notification");

    rdcu_cq_tx_level(&p->cq, 3);
    rdcu_cq_tx_level(&p->cq, 1);
    hw.notice_fail = 1;
    comd_timer_notify_port(&d, p, 0);
    rdcu_cq_tx_level(&p->cq, 3);
    hw.notice_fail = 0;
    comd_timer_notify_port(&d, p, 0);
    check(hw.notices == 2, "transmit rearm cancels its failed notification");

    rdcu_cq_cevt(&p->cq, RDCU_CQ_EV_RXCHAR);
    rdcu_cq_event(&p->cq, RDCU_CQ_EV_RXCHAR);
    hw.notice_fail = 1;
    comd_timer_notify_port(&d, p, 0);
    (void)rdcu_cq_cevtget(&p->cq, RDCU_CQ_EV_RXCHAR);
    hw.notice_fail = 0;
    comd_timer_notify_port(&d, p, 0);
    check(hw.notices == 3, "cleared events cancel their failed notification");

    memset(&reply, 0, sizeof(reply));
    reply.tx_core = 65535u;
    reply.tx_ring = 2u;
    usb_snapshot(p, &reply, hw.now);
    comd_timer_notify_port(&d, p, 0);
    check(p->usb_remote_tx == 65537UL && hw.notices == 3,
          "remote transmit subtotal preserves the 16-bit carry");

    rdcu_cq_event(&p->cq, RDCU_CQ_EV_RXCHAR);
    hw.notice_fail = 1;
    comd_timer_notify_port(&d, p, 0);
    hw.notice_fail = 0;
    check(rdcu_comd_enable(&d, 0, 0x4111, RDCU_CQ_TRIG_NONE, RDCU_CQ_TRIG_NONE),
          "replace the registration after a failed event post");
    comd_timer_notify_port(&d, p, 0);
    check(hw.notices == 4, "new registration discards the old failed notification");
}

static void usb_task_transmit(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, OPEN_ACK, OPEN_ACK, OPEN_ACK, RELEASE
    };
    usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
    task_reset();
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0 &&
          rdcu_comd_enable(&d, 0, 0x4110, RDCU_CQ_TRIG_NONE, 2),
          "register transmit notification for a foreground USB write");
    usb.data_spans = 1;
    usb.movement[3].taken = 3;
    usb.movement[3].inflight = 2;
    usb.movement[3].ring = 1;
    usb.movement[4].inflight = 1;
    usb.movement[4].ring = 1;
    usb.movement[5].ring = 1;
    check(rdcu_comd_write(&d, 0, "ABC", 3) == 3 && !d.uart[0].cq.txcount,
          "foreground USB write stages bytes directly in the resident ring");
    task_timer();
    task_run_wake();
    task_timer();
    check(!hw.notices, "USB transmit wait includes ring-only and in-flight bytes at the trigger");
    task_run_wake();
    task_timer();
    check(hw.notices == 1 && hw.cause == RDCU_CQ_CN_TRANSMIT,
          "resident USB transmit count crossing below a positive trigger posts once");
    check(!rdcu_comd_trmcom(&d, 0), "close after transmit threshold");
    locked();
}

static void usb_task_win30(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, OPEN_ACK, RELEASE
    };
    const struct rdcu_comd_events *events;

    usb_script(RDCU_COMD_REAL, steps, sizeof(steps) / sizeof(steps[0]));
    task_reset();
    d.host.win31 = 0;
    dcb.BaudRate = 9600;
    dcb.ByteSize = 8;
    dcb.StopBits = dcb.Parity = 0;
    check(rdcu_comd_inicom(&d, 0, &dcb) == 0,
          "Windows 3.0 starts idle service without EnableNotification");
    events = rdcu_comd_cevt(&d, 0, RDCU_CQ_EV_RXCHAR);
    usb.data_spans = 1;
    task.fail_acquire = 1;
    task_timer();
    task_run_wake();
    check(!d.task_posted && task.refs == 1 && usb.next == 3,
          "failed acquisition acknowledges a consumed wake");
    task.fail_acquire = 0;
    task.missing_turn = 1;
    task_timer();
    check(task.post_pending == 2, "next timer recovers after failed acquisition");
    if (task.post_pending < 2)
        return;
    task_run_wake();
    check(!d.task_posted && task.refs == 1 && usb.next == 3,
          "missing turn acknowledges the consumed wake and frees its instance");
    task.missing_turn = 0;
    task.missing_entry = 1;
    task_timer();
    task_run_wake();
    task.missing_entry = 0;
    {
        unsigned i, old_wake = d.task_wake;

        for (i = 0; i < RDCU_CSV_WAKE_AGE; i++)
            task_timer();
        check(task.post_pending == 4 && old_wake != d.task_wake,
              "timer expires an unacknowledged wake with a fresh wake number");
        (void)service_window(endpoint, RDCU_CSV_WAKE, old_wake, (long)task.serial);
        check(d.task_posted && usb.next == 3,
              "late wake cannot consume the successor's latch");
    }

    usb.movement[3].returned = 1;
    usb.movement[3].pairs[0] = 'r';
    task_timer();
    task_run_wake();
    check(events && (events->word & RDCU_CQ_EV_RXCHAR) &&
          d.uart[0].cq.rxcount == 1 && !hw.notices,
          "Windows 3.0 idle service updates the event word without WM_COMMNOTIFY");
    check(!rdcu_comd_trmcom(&d, 0), "Windows 3.0 closes after idle service");
    locked();
}


static void usb_task_cleanup(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, {0, 5, USB_REPLY_AX, 0, 0, 0, 0, 0, 0, 0},
        {2, 5, USB_REPLY_AX, 0, 0, 0, 0, 0, 0, 0},
        {2, 5, USB_REPLY_AX, COMD_USB_OPEN_MS - COMD_USB_CALL_MS, 0, 0, 0, 0, 0, 0},
        {2, 5, USB_REPLY_AX, 0, 0, 0, 0, 0, 0, 0},
        RELEASE
    };

    usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
    task_reset();
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
          d.uart[0].usb_token && !d.uart[0].open && !d.uart[0].cq.rx &&
          task.serial && !task.stops,
          "failed open leaves a cleanup-only registration without USER queues");
    task_timer();
    task_run_wake();
    check(usb.next == 6 && task.post_pending == 1 && !task.stops,
          "blocked cleanup makes one release attempt and waits for the next tick");
    task_timer();
    task_run_wake();
    check(usb.next == 7 && !d.uart[0].usb_token && !usb.selector &&
          task.stops == 1 && task.refs == 1,
          "terminal cleanup retires the endpoint and frees the final selector");
    locked();
}

#define LEASE_OK {4, 0, 0, 0, 0, 0, 0, 0, 0, 0}
#define LEASE_BUSY(ms) {4, 5, USB_REPLY_AX, ms, 0, 0, 0, 0, 0, 0}
#define RELEASE_BUSY {2, 5, USB_REPLY_AX, 0, 0, 0, 0, 0, 0, 0}
#define AWAY_STATUS {3, 7, 0, 0, 0, 0, 0, 0, 0, 0}

static void usb_open_pair(void)
{
    usb_enable_slot_tokens();
    check(!rdcu_comd_inicom(&d, 0, &dcb) && !queues(1, 8) &&
          !rdcu_comd_inicom(&d, 1, &dcb) &&
          d.uart[0].usb_token != d.uart[1].usb_token &&
          d.uart[0].cq.rx != d.uart[1].cq.rx &&
          d.uart[0].cq.tx != d.uart[1].cq.tx, "open independent USB slots and queues");
}

static void usb_switch_lifecycle(void)
{
    static const struct usb_reply retry[] = {
        TAKE, STAGE, OPEN_ACK, LEASE_BUSY(0), LEASE_OK, LEASE_OK, RELEASE
    };
    static const struct usb_reply partial[] = {
        TAKE, STAGE, OPEN_ACK, TAKE, STAGE, OPEN_ACK,
        LEASE_OK, LEASE_BUSY(0), LEASE_BUSY(0),
        LEASE_BUSY(0), LEASE_OK, RELEASE, RELEASE
    };
    static const struct usb_reply late[] = {
        TAKE, STAGE, OPEN_ACK, LEASE_BUSY(110), RELEASE
    };
    static const struct usb_reply exit_steps[] = {
        TAKE, STAGE, OPEN_ACK, TAKE, STAGE, OPEN_ACK,
        LEASE_OK, LEASE_OK, RELEASE_BUSY, LEASE_OK, RELEASE
    };
    unsigned mode;

    fresh(RDCU_COMD_REAL);
    check(queues(0, 8) == 0 && rdcu_comd_inicom(&d, 0, &dcb) == 0 &&
          rdcu_comd_suspend(&d) && d.uart[0].hooked && hw.users[4] == 1 &&
          rdcu_comd_reactivate(&d),
          "real-mode suspend leaves the UART vector installed");
    (void)rdcu_comd_trmcom(&d, 0);
    locked();

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        usb_script(mode, retry, sizeof(retry) / sizeof(retry[0]));
        task_reset();
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open switch fixture");
        task_timer();
        check(rdcu_comd_suspend(&d) && usb.next == 5 && d.suspended &&
              !usb.lease_arg[3] && !usb.lease_arg[4],
              "a refused hold retries before DOS handoff");
        task_run_wake();
        check(usb.next == 5, "a queued wake cannot transfer while suspended");
        check(rdcu_comd_reactivate(&d) && usb.next == 6 && usb.lease_arg[5] == 1 &&
              !d.suspended, "renew acknowledges before service resumes");
        check(rdcu_comd_trmcom(&d, 0) == 0, "close after renewal");

        usb_script(mode, partial, sizeof(partial) / sizeof(partial[0]));
        task_reset();
        usb_open_pair();
        usb.hold_limit = 3;
        check(!rdcu_comd_suspend(&d) && usb.next == 11 && !d.suspended &&
              usb.turn_slot[6] == 3 && usb.turn_slot[7] == 2 &&
              usb.turn_slot[8] == 2 && usb.turn_slot[9] == 2 &&
              usb.turn_slot[10] == 3 && usb.lease_arg[10] == 1,
              "hold turn exhaustion rolls back the acknowledged port only");
        check(usb.hold_calls[2] == 3, "hold stops after three calls to the refusing slot");
        rdcu_comd_shutdown(&d, 1);

        usb_script(mode, late, sizeof(late) / sizeof(late[0]));
        task_reset();
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open timed switch fixture");
        check(!rdcu_comd_suspend(&d) && usb.next == 4 && !d.suspended,
              "hold deadline prevents another refused call");
        rdcu_comd_shutdown(&d, 1);

        usb_script(mode, exit_steps, sizeof(exit_steps) / sizeof(exit_steps[0]));
        task_reset();
        usb_open_pair();
        check(rdcu_comd_suspend(&d) && usb.next == 8, "WEP fixture holds both ports");
        rdcu_comd_shutdown(&d, 1);
        check(usb.next == 11 && usb.releases == 2 && usb.lease_arg[9] == 1 &&
              usb.turn_slot[10] == 2 && !task.stops && !usb.selector,
              "system exit visits every token and renews a refused held release without USER");
        locked();
    }
}

static void usb_queue_close_lifecycle(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, RELEASE_BUSY, RELEASE_BUSY, RELEASE
    };
    unsigned mode;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        unsigned char rx[8], tx[8];
        unsigned i;
        struct rdcu_comd_queues replacement;

        usb_script(mode, steps, sizeof(steps) / sizeof(steps[0]));
        task_reset();
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open queue lifetime fixture");
        replacement.rx = rx;
        replacement.tx = tx;
        replacement.rxsize = 2;
        replacement.txsize = sizeof(tx);
        check(rdcu_comd_setque(&d, 0, &replacement) == 0 &&
              d.uart[0].cq.rx == rx && d.uart[0].cq.rxsize == 2 && usb.next == 3,
              "SETQUE adopts a capacity below the saved receive limits, as $SETQUE does");
        replacement.rxsize = sizeof(rx) - 1;
        replacement.txsize = sizeof(tx) - 2;
        task_timer();
        memset(usb.block + RDCU_SERXFER_STAGE_RX, 0x5a, 2048);
        memset(usb.block + RDCU_SERXFER_STAGE_TX, 0xa5, 1024);
        check(rdcu_comd_setque(&d, 0, &replacement) == 0 &&
              d.uart[0].cq.rx == rx && d.uart[0].cq.tx == tx && usb.next == 3 &&
              d.uart[0].cq.rxsize == sizeof(rx) - 1 &&
              d.uart[0].cq.txsize == sizeof(tx) - 2,
              "SETQUE adopts valid USER queues without a DOS exchange");
        for (i = 0; i < 2048 && usb.block[RDCU_SERXFER_STAGE_RX + i] == 0x5a; i++)
            ;
        check(i == 2048, "SETQUE leaves the complete receive staging span alone");
        for (i = 0; i < 1024 && usb.block[RDCU_SERXFER_STAGE_TX + i] == 0xa5; i++)
            ;
        check(i == 1024, "SETQUE leaves the complete transmit staging span alone");
        task_run_wake();
        check(usb.next == 3, "retired queue wake leaves replacement storage alone");
        task_timer();
        check(rdcu_comd_trmcom(&d, 0) == RDCU_COMD_CLOSE_TIMEOUT &&
              usb.next == 5 && d.uart[0].usb_token && !d.uart[0].cq.rx,
              "refused close retains only a cleanup token");
        task_run_wake();
        check(usb.next == 5, "retired open wake cannot consume a cleanup token");
        task_timer();
        task_run_wake();
        check(usb.next == 6 && !d.uart[0].usb_token, "fresh cleanup wake releases refused close");
        locked();
    }
}

static void usb_retake_lifecycle(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK,
        {3, 7, 0, 0, 0, 0, 0, 0, 0, 0}, AWAY_STATUS, AWAY_STATUS,
        TAKE, CONTROL_STAGE(1), CONTROL_ACK(1), RELEASE
    };
    unsigned mode;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        struct rdcu_cq *q = &d.uart[0].cq;

        usb_script(mode, steps, sizeof(steps) / sizeof(steps[0]));
        task_reset();
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open re-take fixture");
        q->brk = 1;
        q->dtr = 0;
        q->rts = 1;
        (void)rdcu_cq_tx(q, 'x');
        (void)rdcu_cq_ctx(q, 'y');
        usb.ready_step = 5;
        usb.guarded_script = 1;
        (void)rdcu_comd_stacom(&d, 0, NULL);
        check(!q->txcount && !q->txim, "AWAY discards pending USER output");
        task_timer();
        task_run_wake();
        check(!usb.early_takes, "AWAY waits for a ready reply");
        usb.ended = USB_TEST_TOKEN;
        usb.lifecycle_token = USB_TEST_TOKEN + 0x100UL;
        usb.release_token = usb.lifecycle_token;
        task_timer();
        task_run_wake();
        check(usb.next == 9 && !d.uart[0].usb_ended && !q->brk &&
              d.uart[0].usb_token == usb.lifecycle_token && !q->txcount && !q->txim &&
              usb.sent[7].baud == 14400 && usb.sent[7].xon == 'a' &&
              (usb.sent[7].flags & (RDCU_SERXFER_F_SETTINGS | RDCU_SERXFER_F_REPLAY)) ==
                                   (RDCU_SERXFER_F_SETTINGS | RDCU_SERXFER_F_REPLAY),
              "ready re-take restores the saved DCB without USER output");
        check((usb.sent[7].flags & (RDCU_SERXFER_F_DTR | RDCU_SERXFER_F_RTS)) ==
                                   RDCU_SERXFER_F_RTS, "re-take replays the saved modem levels");
        check(!(usb.sent[7].flags & RDCU_SERXFER_F_BREAK), "re-take does not replay break");
        (void)rdcu_comd_trmcom(&d, 0);
        locked();
    }
}

static void usb_retake_failures(void)
{
    static const struct usb_reply partial[] = {
        TAKE, STAGE, OPEN_ACK, TAKE, STAGE, OPEN_ACK,
        AWAY_STATUS, AWAY_STATUS, AWAY_STATUS, TAKE, CONTROL_STAGE(1), CONTROL_ACK(1),
        {3, 5, 0, 0, 0, 0, 0, 0, 0, RDCU_SERXFER_WORK_MISMATCH},
        RELEASE, {2, 5, 0, 0, 0, 0, 0, 0, 0, RDCU_SERXFER_WORK_MISMATCH}
    };
    static const struct usb_reply late[] = {
        TAKE, STAGE, OPEN_ACK, AWAY_STATUS, AWAY_STATUS, TAKE,
        CONTROL_STAGE(1), {0, 0, 0, 2000, 1, 1, 255, 0, 4, 0}, RELEASE
    };
    static const struct usb_reply failed[] = {
        TAKE, STAGE, OPEN_ACK, AWAY_STATUS, AWAY_STATUS,
        {1, 2, 0, 0, 0, 0, 0, 0, 0, 0}, RELEASE
    };
    unsigned mode;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        usb_script(mode, partial, sizeof(partial) / sizeof(partial[0]));
        task_reset();
        usb_open_pair();
        (void)rdcu_comd_stacom(&d, 0, NULL);
        (void)rdcu_comd_stacom(&d, 1, NULL);
        usb.ready_step = 8;
        usb.live[2] = usb.next_token[2];
        task_timer();
        task_run_wake();
        check(usb.next == 14 && usb.releases == 1 &&
              !d.uart[0].usb_token && d.uart[0].usb_ended &&
              d.uart[1].usb_ended && rdcu_comd_write(&d, 0, "x", 1) == 0 &&
              rdcu_comd_write(&d, 1, "y", 1) == 0,
              "a conflicting second re-take rolls back the first live token");
        task_timer();
        check(usb.next == 14 && !d.task_posted, "a conflicting owner leaves the handle failed");
        (void)rdcu_comd_trmcom(&d, 0);
        (void)rdcu_comd_trmcom(&d, 1);
        check(usb.live[2] == usb.next_token[2], "release of an ended token leaves its successor intact");

        usb_script(mode, late, sizeof(late) / sizeof(late[0]));
        task_reset();
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open timed re-take fixture");
        (void)rdcu_comd_stacom(&d, 0, NULL);
        usb.ready_step = 4;
        usb.ended = USB_TEST_TOKEN;
        usb.lifecycle_token = USB_TEST_TOKEN + 0x100UL;
        usb.release_token = usb.lifecycle_token;
        task_timer();
        task_run_wake();
        check(usb.next == 9 && usb.releases == 1 &&
              !d.uart[0].usb_token && d.uart[0].usb_ended,
              "the two-second re-take ceiling rejects a late applied acknowledgement");
        (void)rdcu_comd_trmcom(&d, 0);

        usb_script(mode, failed, sizeof(failed) / sizeof(failed[0]));
        task_reset();
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open absent re-take fixture");
        (void)rdcu_comd_stacom(&d, 0, NULL);
        usb.ready_step = 4;
        usb.ended = USB_TEST_TOKEN;
        task_timer();
        task_run_wake();
        task_timer();
        check(usb.next == 6 && !d.task_posted && d.uart[0].usb_ended &&
              rdcu_comd_write(&d, 0, "x", 1) == 0,
              "ABSENT during re-take stays failed until close");
        (void)rdcu_comd_trmcom(&d, 0);
        locked();
    }
}

static void usb_cleanup_bounds(void)
{
    static const struct usb_reply renewal[] = {
        TAKE, STAGE, OPEN_ACK, LEASE_OK,
        LEASE_BUSY(0), LEASE_BUSY(0), LEASE_BUSY(0), LEASE_OK, RELEASE
    };
    static const struct usb_reply cleanup[] = {
        TAKE, STAGE, OPEN_ACK, RELEASE_BUSY, RELEASE_BUSY,
        RELEASE_BUSY, RELEASE_BUSY, RELEASE_BUSY, RELEASE
    };
    static const struct usb_reply late[] = {
        TAKE, STAGE, OPEN_ACK, {2, 5, USB_REPLY_AX, 1945, 0, 0, 0, 0, 0, 0}, RELEASE
    };
    unsigned mode, i;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        usb_script(mode, renewal, sizeof(renewal) / sizeof(renewal[0]));
        task_reset();
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open deferred renewal fixture");
        check(rdcu_comd_suspend(&d) && !rdcu_comd_reactivate(&d) &&
              usb.next == 7 && !d.suspended && rdcu_comd_write(&d, 0, "x", 1) == 0,
              "refused renewal leaves the port disarmed");
        task_timer();
        task_run_wake();
        check(usb.next == 8 && usb.lease_arg[7] == 1 && !d.uart[0].usb_held,
              "deferred renewal makes one ring-only attempt in task context");
        (void)rdcu_comd_trmcom(&d, 0);

        usb_script(mode, cleanup, sizeof(cleanup) / sizeof(cleanup[0]));
        task_reset();
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open cleanup limit fixture");
        check(rdcu_comd_trmcom(&d, 0) == RDCU_COMD_CLOSE_TIMEOUT, "close refuses through its retry");
        for (i = 0; i < 3; i++) {
            task_timer();
            task_run_wake();
        }
        task_timer();
        usb.guarded_script = 1;
        usb.steps = 8;
        if (d.task_posted)
            task_run_wake();
        check(usb.cleanup_calls == 3 && d.uart[0].usb_token,
              "cleanup stops after three refused task turns");
        usb.steps = 9;
        rdcu_comd_shutdown(&d, 1);

        usb_script(mode, cleanup, 6);
        task_reset();
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open cleanup deadline fixture");
        hw.now = 0xffffff80UL;
        check(rdcu_comd_trmcom(&d, 0) == RDCU_COMD_CLOSE_TIMEOUT, "close leaves a cleanup token");
        hw.now = d.uart[0].usb_retry_start + 1925;
        task_timer();
        check(usb.next == 5 && !d.task_posted && d.uart[0].usb_token,
              "cleanup stops at its two-second deadline");
        hw.now = d.uart[0].usb_retry_start;
        task_timer();
        check(!d.task_posted && !d.uart[0].usb_retries,
              "expired cleanup stays disarmed after a full clock cycle");
        rdcu_comd_shutdown(&d, 1);

        usb_script(mode, cleanup, 6);
        task_reset();
        check(!rdcu_comd_inicom(&d, 0, &dcb), "open cleanup without helper fixture");
        check(rdcu_comd_trmcom(&d, 0) == RDCU_COMD_CLOSE_TIMEOUT,
              "refused close leaves a token before the helper exits");
        (void)rdcu_comd_task_lost(&d, d.task_window, d.task_serial);
        hw.now = d.uart[0].usb_retry_start + 2000;
        task_timer();
        check(!d.uart[0].usb_retries, "expiry disarms cleanup even after helper exit");
        rdcu_comd_shutdown(&d, 1);
        usb_script(mode, late, sizeof(late) / sizeof(late[0]));
        task_reset();
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0, "open delayed release fixture");
        check(rdcu_comd_trmcom(&d, 0) == RDCU_COMD_CLOSE_TIMEOUT &&
              usb.next == 4 && d.uart[0].usb_token && !d.uart[0].cq.rx,
              "close does not retry a release that reaches the two-second ceiling");
        task_timer();
        check(usb.next == 4 && !d.task_posted, "late close has spent the cleanup budget");
        rdcu_comd_shutdown(&d, 1);
        locked();
    }
}

static void usb_deferred_hold_failure(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, TAKE, STAGE, OPEN_ACK,
        LEASE_OK, LEASE_BUSY(0), LEASE_BUSY(0), LEASE_BUSY(0),
        LEASE_BUSY(0), LEASE_BUSY(0), LEASE_BUSY(0),
        LEASE_BUSY(0), LEASE_BUSY(0), LEASE_BUSY(0),
        RELEASE_BUSY, RELEASE, RELEASE
    };
    unsigned mode, i;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        struct rdcu_comd_port *p = &d.uart[0];
        struct rdcu_cq_comstat status;
        int failed;

        usb_script(mode, steps, sizeof(steps) / sizeof(steps[0]));
        task_reset();
        usb_open_pair();
        usb.hold_limit = 3;
        check(!rdcu_comd_suspend(&d) && usb.next == 13 &&
              p->usb_held && !d.uart[1].usb_held, "partial rollback defers only the held slot");
        d.uart[1].task_busy = 1;
        p->cq.dcb.fBinary = 1;
        p->cq.rxm = 0xff;
        (void)rdcu_cq_rx_pair(&p->cq, 'r', 0);
        (void)rdcu_cq_tx(&p->cq, 't');
        for (i = 0; i < 3; i++) {
            task_timer();
            task_run_wake();
        }
        failed = p->usb_ended && !p->cq.txcount &&
                 (rdcu_comd_stacom(&d, 0, &status) & RDCU_CQ_CE_MODE) &&
                 rdcu_comd_reccom(&d, 0) == 'r';
        check(failed, "exhausted renewal fails the handle but preserves readable USER input");
        if (failed) {
            task_timer();
            if (d.task_posted)
                task_run_wake();
            check(usb.next == 17 && p->usb_held && p->usb_token,
                  "refused cleanup keeps the failed hold available for close or WEP");
            rdcu_comd_shutdown(&d, 1);
        }
        locked();
    }
}

static void usb_transient_retake(void)
{
    static const struct usb_reply script[] = {
        TAKE, STAGE, OPEN_ACK, TAKE, STAGE, OPEN_ACK,
        AWAY_STATUS, AWAY_STATUS,
        AWAY_STATUS, TAKE, CONTROL_STAGE(1), CONTROL_ACK(1),
        AWAY_STATUS, {1, 5, USB_REPLY_AX, 0, 0, 0, 0, 0, 0, 0},
        AWAY_STATUS, TAKE, CONTROL_STAGE(1), CONTROL_ACK(1),
        RELEASE, RELEASE
    };
    struct usb_reply steps[sizeof(script) / sizeof(script[0])];
    unsigned mode, away;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++)
        for (away = 0; away <= 1; away++) {
            memcpy(steps, script, sizeof(steps));
            if (away) {
                steps[13].status = RDCU_E_AWAY;
                steps[13].shape = 0;
            }
            usb_script(mode, steps, sizeof(steps) / sizeof(steps[0]));
            task_reset();
            usb_open_pair();
            (void)rdcu_comd_stacom(&d, 0, NULL);
            (void)rdcu_comd_stacom(&d, 1, NULL);
            usb.ready_step = 8;
            usb.guarded_script = 1;
            task_timer();
            task_run_wake();
            check(usb.next == 14 && !usb.releases && !d.uart[0].usb_ended &&
                  d.uart[1].usb_ended && d.uart[1].usb_token == usb.ended_slot[2],
                  "transient conditional TAKE preserves another slot's completed replay");
            if (usb.next == 14 && !usb.releases) {
                d.uart[0].task_busy = 1;
                task_timer();
                task_run_wake();
                check(usb.next == 18 && !d.uart[1].usb_ended &&
                      d.uart[1].usb_token == usb.live[2],
                      "next wake retries the ended token and completes replay");
                d.uart[0].task_busy = 0;
                rdcu_comd_shutdown(&d, 1);
            }
            locked();
        }
}

static void usb_close_drain_cases(void)
{
    static const struct usb_reply steps[] = { TAKE, STAGE, OPEN_ACK, RELEASE };
    unsigned mode, timeout;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++)
        for (timeout = 0; timeout <= 3; timeout++) {
            struct rdcu_comd_port *p = &d.uart[0];
            int result;

            usb_script(mode, steps, sizeof(steps) / sizeof(steps[0]));
            task_reset();
            usb.close_case = timeout + 1;
            dcb.CtsTimeout = 100;
            check(!rdcu_comd_inicom(&d, 0, &dcb), "open close drain fixture");
            (void)rdcu_cq_tx(&p->cq, 'x');
            result = rdcu_comd_trmcom(&d, 0);
            if (timeout == 3)
                check(result == RDCU_COMD_CLOSE_TIMEOUT && usb.releases == 1 &&
                      !usb.close_status && usb.close_transfers == 1,
                      "close reserves time for the pending RELEASE before another drain call");
            else if (timeout == 2)
                check(result == RDCU_COMD_CLOSE_TIMEOUT && usb.releases == 1 &&
                      usb.close_status == 2 && usb.close_transfers == 1,
                      "two-second close ceiling releases pending core output");
            else if (timeout)
                check(result == RDCU_COMD_CLOSE_TIMEOUT && usb.releases == 1 &&
                      usb.close_status == 1 && usb.close_transfers == 1,
                      "DCB expiry releases the undrained token and returns close timeout");
            else
                check(!result && usb.releases == 1 && usb.close_status == 3 &&
                      usb.close_transfers == 1,
                      "close sends USER output and waits for the ring and bridge");
            locked();
        }

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        struct usb_reply retry[] = { TAKE, STAGE, OPEN_ACK, RELEASE_BUSY, RELEASE };

        usb_script(mode, steps, sizeof(steps) / sizeof(steps[0]));
        task_reset();
        usb.close_case = 4;
        check(!rdcu_comd_inicom(&d, 0, &dcb), "open rollover drain fixture");
        hw.now = 0xffffff80UL;
        (void)rdcu_cq_tx(&d.uart[0].cq, 'x');
        check(rdcu_comd_trmcom(&d, 0) == RDCU_COMD_CLOSE_TIMEOUT &&
              hw.now < 2000 && usb.next == 4 && usb.releases == 1 &&
              !usb.close_status && usb.close_transfers == 1,
              "rollover close releases before another drain call");
        locked();

        for (timeout = 0; timeout <= 1; timeout++) {
            retry[3].elapsed = COMD_USB_OPEN_MS - COMD_USB_CALL_MS - timeout;
            usb_script(mode, retry, sizeof(retry) / sizeof(retry[0]));
            task_reset();
            check(!rdcu_comd_inicom(&d, 0, &dcb), "open rollover release retry fixture");
            hw.now = 0xffffff80UL;
            check(rdcu_comd_trmcom(&d, 0) == (timeout ? 0 : RDCU_COMD_CLOSE_TIMEOUT) &&
                  hw.now < 2000 && usb.next == 4 + timeout &&
                  usb.releases == 1 + timeout && usb.close_transfers == 0 &&
                  usb.close_status == 0,
                  "rollover release retries only before the reserve boundary");
            rdcu_comd_shutdown(&d, 1);
            locked();
        }
    }
}

static void usb_uncertain_hold(void)
{
    struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, {4, 0, USB_REPLY_BAD_LENGTH, 56, 0, 0, 0, 0, 0, 0},
        RELEASE
    };
    unsigned mode;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        int rolled_back;

        steps[3].shape = mode == RDCU_COMD_REAL ? USB_REPLY_LOST : USB_REPLY_BAD_LENGTH;
        usb_script(mode, steps, sizeof(steps) / sizeof(steps[0]));
        task_reset();
        check(!rdcu_comd_inicom(&d, 0, &dcb), "open uncertain hold fixture");
        rolled_back = !rdcu_comd_suspend(&d) && !usb.held[3] && usb.releases == 1 &&
                      !d.uart[0].usb_token;
        check(rolled_back, "lost hold acknowledgement rolls back the committed hold");
        if (rolled_back)
            check(!usb.selector && !d.usb.segment && !rdcu_comd_trmcom(&d, 0),
                  "last uncertain hold release frees the mapping before closing the failed handle");
        rdcu_comd_shutdown(&d, 1);
        locked();
    }
}

static void usb_setque_notification(void)
{
    static const struct usb_reply steps[] = { TAKE, STAGE, OPEN_ACK, RELEASE };
    struct rdcu_comd_queues replacement;
    struct rdcu_comd_port *p = &d.uart[0];
    unsigned char new_rx[8], new_tx[8];

    usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
    task_reset();
    check(!rdcu_comd_inicom(&d, 0, &dcb), "open queue notification fixture");
    p->window = 0x4110;
    rdcu_cq_enable(&p->cq, 1, 1, 2);
    rdcu_cq_cevt(&p->cq, RDCU_CQ_EV_RXCHAR);
    rdcu_cq_tx_level(&p->cq, 3);
    rdcu_cq_tx_level(&p->cq, 1);
    rdcu_cq_event(&p->cq, RDCU_CQ_EV_RXCHAR);
    hw.notice_fail = 1;
    task_timer();
    check(hw.notices == 1 && hw.cause == (RDCU_CQ_CN_TRANSMIT | RDCU_CQ_CN_EVENT),
          "old queues have an actual failed transmit and event post");
    replacement.rx = new_rx;
    replacement.tx = new_tx;
    replacement.rxsize = sizeof(new_rx);
    replacement.txsize = sizeof(new_tx);
    check(!rdcu_comd_setque(&d, 0, &replacement), "replace queues after failed post");
    hw.notice_fail = 0;
    task_timer();
    check(hw.notices == 2 && hw.cause == RDCU_CQ_CN_EVENT,
          "replacement retires failed transmit while retaining the independent event");
    rdcu_comd_shutdown(&d, 1);
    locked();
}

static void usb_open_after_switch(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, RELEASE, TAKE, STAGE, OPEN_ACK, RELEASE,
        TAKE, STAGE, OPEN_ACK, RELEASE, TAKE, STAGE, OPEN_ACK, RELEASE,
        TAKE, STAGE, OPEN_ACK, LEASE_OK, LEASE_OK,
        TAKE, STAGE, OPEN_ACK, RELEASE, RELEASE
    };
    static char large[65535], receive[256], transmit[256];
    static char second_rx[16], second_tx[16];
    struct rdcu_comd_queues q;
    unsigned mode;
    unsigned long token;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        usb_script(mode, steps, sizeof(steps) / sizeof(steps[0]));
        task_reset();
        d.host.win31 = mode == RDCU_COMD_STANDARD;
        usb_enable_slot_tokens();
        memset(&dcb, 0, sizeof(dcb));
        dcb.BaudRate = 9600;
        dcb.ByteSize = 8;
        dcb.fBinary = 1;
        dcb.XonChar = 0x11;
        dcb.XoffChar = 0x13;
        dcb.XonLim = dcb.XoffLim = 10;

        q.rx = receive;
        q.tx = transmit;
        /* $SETCOM checks no limit against the queue: XonLim and XoffLim 10
           open a one-byte receive queue, as OpenComm's 1/1 does on stock. */
        q.rxsize = q.txsize = 1;
        check(!rdcu_comd_setque(&d, 0, &q) &&
              !rdcu_comd_inicom(&d, 0, &dcb) && usb.sent[1].xon_lim == 10 &&
              usb.sent[1].xoff_lim == 10 && usb.sent[1].user_rx_capacity == 1 &&
              !rdcu_comd_trmcom(&d, 0) && usb.next == 4,
              "1/1 USB queues open with limits above the capacity and close");
        q.rxsize = q.txsize = 256;
        check(!rdcu_comd_setque(&d, 0, &q) &&
              !rdcu_comd_inicom(&d, 0, &dcb) && !rdcu_comd_trmcom(&d, 0),
              "256/256 USB queues open and close before the switch");
        q.rx = large;
        q.rxsize = sizeof(large);
        q.txsize = 1;
        check(!rdcu_comd_setque(&d, 0, &q) &&
              !rdcu_comd_inicom(&d, 0, &dcb) && !rdcu_comd_trmcom(&d, 0),
              "65535/1 USB queues open and close before the switch");
        q.rx = receive;
        q.tx = large;
        q.rxsize = 1;
        q.txsize = sizeof(large);
        check(!rdcu_comd_setque(&d, 0, &q) &&
              !rdcu_comd_inicom(&d, 0, &dcb) && !rdcu_comd_trmcom(&d, 0) &&
              usb.next == 16, "1/65535 USB queues open and close");

        check(rdcu_comd_suspend(&d) && rdcu_comd_reactivate(&d) && usb.next == 16,
              "the empty switch succeeds without touching USB leases");
        q.tx = transmit;
        q.rxsize = q.txsize = 16;
        check(!rdcu_comd_setque(&d, 0, &q) &&
              !rdcu_comd_inicom(&d, 0, &dcb) && usb.next == 19,
              "16/16 USB queues open after the empty switch");
        check(!d.suspended && !d.switching && !d.usb.busy,
              "the empty switch and reopen leave no transition or frame reserved");
        if (!d.uart[0].open) {
            locked();
            continue;
        }

        token = d.uart[0].usb_token;
        check(rdcu_comd_suspend(&d) && usb.held[3] && d.uart[0].usb_held &&
              d.uart[0].usb_token == token,
              "suspend holds the open USB port");
        check(rdcu_comd_reactivate(&d) && !usb.held[3] && !d.uart[0].usb_held &&
              d.uart[0].usb_token == token,
              "reactivate renews the open USB port");
        q.rx = second_rx;
        q.tx = second_tx;
        check(!rdcu_comd_setque(&d, 1, &q) && !rdcu_comd_inicom(&d, 1, &dcb) &&
              d.uart[1].usb_token && d.uart[1].usb_token != token,
              "a second USB port opens after lease renewal");
        check(!rdcu_comd_trmcom(&d, 1) && !rdcu_comd_trmcom(&d, 0) &&
              usb.next == sizeof(steps) / sizeof(steps[0]),
              "both USB ports close after the switch");
        locked();
    }
}

static void usb_open_after_refusal(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, {0, RDCU_E_BUSY, USB_REPLY_AX, 0, 0, 0, 0, 0, 0, 0},
        RELEASE_BUSY, RELEASE_BUSY, RELEASE_BUSY, RELEASE,
        TAKE, STAGE, OPEN_ACK, RELEASE
    };
    static const struct usb_reply pending[] = { RELEASE_BUSY, RELEASE_BUSY, RELEASE,
                                               TAKE, STAGE, OPEN_ACK, RELEASE };

    usb_script(RDCU_COMD_REAL, steps, sizeof(steps) / sizeof(steps[0]));
    check(!queues(0, 1), "install the smallest USER queues");
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) && usb.next == 7 &&
          !d.uart[0].usb_token && !d.uart[0].cq.rx && !d.uart[0].cq.tx,
          "limits above a one-byte queue reach TAKE, and its refusal detaches both USER queues");
    locked();

    usb_script(RDCU_COMD_REAL, steps, sizeof(steps) / sizeof(steps[0]));
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
          usb.next == 7 && !d.uart[0].usb_token,
          "refusal after TAKE waits for the pending release");
    if (usb.next == 7) {
        check(!queues(0, 8) && !rdcu_comd_inicom(&d, 0, &dcb) &&
              !rdcu_comd_trmcom(&d, 0) && usb.next == 11,
              "reopen immediately following a failed TAKE initialization");
    }
    locked();

    usb_script(RDCU_COMD_REAL, pending, sizeof(pending) / sizeof(pending[0]));
    if (comd_usb_refresh(&d, 0) >= 0) {
        d.uart[0].usb_slot = 3;
        d.uart[0].usb_token = USB_TEST_TOKEN;
        d.uart[0].closing = 1;
        check(!rdcu_comd_inicom(&d, 0, &dcb) && !rdcu_comd_trmcom(&d, 0) &&
              usb.next == 7, "inicom waits for a prior retirement before attempting a fresh open");
    } else
        check(0, "pending-release transport is mapped");
    locked();
}

static unsigned suspend_usb_at_start(void *ctx, unsigned long *id)
{
    unsigned window = task_open(ctx, id);

    d.suspended = 1;
    return window;
}

static void usb_early_refusal_detaches_queues(void)
{
    struct rdcu_comd_port *p = &d.uart[0];

    usb_script(RDCU_COMD_STANDARD, 0, 0);
    task_reset();
    d.host.task_open = suspend_usb_at_start;
    check(p->cq.rx == rx[0] && p->cq.tx == tx[0],
          "closed USB port borrows both SETQUE buffers");
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) && d.suspended &&
          task.opens == 1 && !usb.next && !p->open && !p->usb_token,
          "USB open refuses before TAKE when suspended during helper startup");
    check(!p->cq.rx && !p->cq.tx,
          "early USB refusal detaches both USER queues");
    locked();
}

static unsigned replace_usb_queue_at_start(void *ctx, unsigned long *id)
{
    check(!queues(0, 7), "install a replacement queue during helper startup");
    return task_open(ctx, id);
}

static void usb_refused_open_preserves_replacement(void)
{
    static const struct usb_reply steps[] = { TAKE, STAGE, OPEN_ACK, RELEASE };
    struct rdcu_comd_port *p = &d.uart[0];

    usb_script(RDCU_COMD_STANDARD, steps, sizeof(steps) / sizeof(steps[0]));
    task_reset();
    d.host.task_open = replace_usb_queue_at_start;
    dcb.fInX = 1;
    dcb.XoffLim = 9;
    check(rdcu_comd_inicom(&d, 0, &dcb) < 0 && !usb.next &&
          !p->usb_token && p->cq.rx == rx[0] && p->cq.tx == tx[0] &&
          p->cq.rxsize == 7 && p->cq.txsize == 7,
          "a refused USB open preserves queues replaced during helper startup");
    d.host.task_open = task_open;
    dcb.XoffLim = 3;
    check(!rdcu_comd_inicom(&d, 0, &dcb) && !rdcu_comd_trmcom(&d, 0),
          "the replacement USB queues serve the next open");
    locked();
}

static void usb_frozen_release(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, {0, RDCU_E_BUSY, USB_REPLY_AX, 0, 0, 0, 0, 0, 0, 0},
        RELEASE
    };
    static const struct usb_reply expired[] = {
        TAKE, STAGE, {0, RDCU_E_BUSY, USB_REPLY_AX, 0, 0, 0, 0, 0, 0, 0},
        {2, RDCU_E_BUSY, USB_REPLY_AX, COMD_USB_OPEN_MS, 0, 0, 0, 0, 0, 0},
        RELEASE
    };
    struct rdcu_comd_port *p = &d.uart[0];
    struct rdcu_comd_queues replacement = {0};
    unsigned long now;

    usb_script(RDCU_COMD_REAL, steps, sizeof(steps) / sizeof(steps[0]));
    usb.frozen_release = 8;
    now = hw.now;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
          usb.cleanup_calls == 4 && hw.now == now && p->usb_token == USB_TEST_TOKEN &&
          p->closing && !p->cq.rx && !p->cq.tx && !d.usb.busy,
          "failed open with a frozen clock bounds BUSY retries and retires the token");
    locked();

    usb_script(RDCU_COMD_REAL, steps + 3, 1);
    check(comd_usb_refresh(&d, 0) >= 0, "map the retired token transport for SETQUE");
    p->usb_slot = 3;
    p->usb_token = USB_TEST_TOKEN;
    usb_retire(&d, p);
    usb.frozen_release = 8;
    now = hw.now;
    replacement.rx = rx[0];
    replacement.tx = tx[0];
    replacement.rxsize = replacement.txsize = 8;
    check(rdcu_comd_setque(&d, 0, &replacement) == IE(HARDWARE) &&
          usb.cleanup_calls == 4 && hw.now == now && p->usb_token == USB_TEST_TOKEN &&
          p->closing && !p->cq.rx && !p->cq.tx && !d.usb.busy,
          "SETQUE with a frozen clock bounds BUSY retries and leaves the token retired");
    usb.frozen_release = 0;
    check(rdcu_comd_setque(&d, 0, &replacement) == 0 && usb.cleanup_calls == 5 &&
          !p->usb_token && !p->closing && p->cq.rx == replacement.rx &&
          p->cq.tx == replacement.tx, "SETQUE adopts replacement queues after cleanup");
    locked();

    usb_script(RDCU_COMD_REAL, expired, sizeof(expired) / sizeof(expired[0]));
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) &&
          usb.cleanup_calls == 1 && p->usb_token && !d.usb.busy,
          "failed open stops release despite unused retries when its deadline expires");
    locked();
}

static void usb_win30_limits(void)
{
    unsigned id = RDCU_COMD_UARTS;

    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, CONTROL_STAGE(1), CONTROL_ACK(1), CONTROL_STAGE(2),
        {0, 0, 0, 0, 2, 2, 255, 0, 12, 0}, LEASE_OK, LEASE_OK, RELEASE
    };

    usb_script(RDCU_COMD_REAL, steps, sizeof(steps) / sizeof(steps[0]));
    task_reset();
    d.host.win31 = 0;
    check(comd_usb_refresh(&d, 0) >= 0, "Windows 3.0 real mode discovers USB");
    /* SetCom300 of Windows 3.0 (IBMCOM.ASM) takes 2 to 19200 and no index. */
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(BAUDRATE) && !usb.next,
          "Windows 3.0 refuses a CBR index before TAKE");
    dcb.BaudRate = 19201;
    check(!queues(0, 8) && rdcu_comd_inicom(&d, 0, &dcb) == IE(BAUDRATE) && !usb.next,
          "Windows 3.0 refuses a rate above 19200 before TAKE");
    dcb.BaudRate = 2;
    check(!queues(0, 8), "Windows 3.0 USB queues after the refusals");
    if (!rdcu_comd_inicom(&d, 0, &dcb)) {
        check(usb.sent[1].baud == 2, "Windows 3.0 sends its lowest rate to the device");
        check(rdcu_comd_getdcb(&d, 0)->BaudRate == 2, "an open at Windows 3.0's lowest rate is in the DCB");
        dcb.BaudRate = 57600;
        check(rdcu_comd_setcom(&d, 0, &dcb) == IE(BAUDRATE) && usb.next == 3,
              "Windows 3.0 SETCOM refuses 57600 before staging");
        dcb.BaudRate = 110;
        check(!rdcu_comd_setcom(&d, 0, &dcb) && rdcu_comd_getdcb(&d, 0)->BaudRate == 110,
              "Windows 3.0 SETCOM sets 110");
        dcb.BaudRate = 2;
        check(rdcu_comd_setcom(&d, 0, &dcb) == IE(HARDWARE) && rdcu_comd_getdcb(&d, 0)->BaudRate == 2,
              "a rate the device refuses is in the DCB, as any other");
        check(rdcu_comd_suspend(&d) && usb.next == 8 && usb.held[3],
              "Windows 3.0 real mode holds USB for a DOS box");
        check(rdcu_comd_reactivate(&d) && usb.next == 9 && !usb.held[3],
              "Windows 3.0 real mode renews USB after a DOS box");
        check(!rdcu_comd_trmcom(&d, 0), "Windows 3.0 real mode closes USB");
    } else {
        check(0, "Windows 3.0 real mode opens USB");
    }
    locked();

    usb_setup(RDCU_COMD_STANDARD);
    d.host.win31 = 0;
    check(comd_usb_refresh(&d, 0) == COMD_USB_UNAVAILABLE &&
          !usb.calls && !usb.descriptor_calls, "withheld mode skips USB discovery");
    check(rdcu_comd_cextfcn(&d, 0, RDCU_COMD_GETMAXCOM) == 0 &&
          rdcu_comd_cextfcn(&d, 0, RDCU_COMD_GETMAXLPT) == 0,
          "Windows 3.0 has no port count escapes: they answer the error word");
    check(rdcu_comd_inicom(&d, id, &dcb) == IE(HARDWARE) && !usb.calls &&
          !usb.descriptor_calls, "withheld mode refuses USB without transport calls");
    open_port(0);
    check(!rdcu_comd_trmcom(&d, 0) && !usb.calls && !usb.descriptor_calls,
          "withheld mode continues to serve the PC UART");
    locked();
}

static void usb_win30_reopen_rx(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, RELEASE, TAKE, STAGE, OPEN_ACK,
        OPEN_ACK, OPEN_ACK, RELEASE
    };
    struct rdcu_cq_comstat status;
    unsigned long old;

    usb_script(RDCU_COMD_REAL, steps, sizeof(steps) / sizeof(steps[0]));
    task_reset();
    d.host.win31 = 0;
    dcb.BaudRate = 9600;
    dcb.Parity = dcb.StopBits = 0;
    dcb.ByteSize = 8;
    check(!rdcu_comd_inicom(&d, 0, &dcb), "open before retiring the Windows 3.0 helper claim");
    old = d.task_serial;
    check(!rdcu_comd_trmcom(&d, 0) && task.stop_pending, "close posts STOP");
    task_yield(NULL);
    check(!owner && !retiring, "STOP retires the old claim");
    check(!queues(0, 8) && !rdcu_comd_inicom(&d, 0, &dcb) &&
          d.task_serial && d.task_serial != old, "reopen claims a fresh helper endpoint");
    usb.data_spans = 1;
    usb.movement[7].returned = usb.movement[8].returned = 1;
    usb.movement[7].pairs[0] = 'A';
    usb.movement[8].pairs[0] = 'B';
    task_timer();
    task_run_wake();
    check(usb.next == 8 && d.uart[0].cq.rxcount == 1 &&
          d.uart[0].cq.rx[0] == 'A', "fresh wake and task turn deliver RX after reopen");
    if (usb.next == 8) {
        check(!rdcu_comd_stacom(&d, 0, &status) && status.cbInQue == 2 &&
              usb.sent[8].rx_room == 7 && d.uart[0].cq.rx[1] == 'B',
              "stacom alone pulls RX for the Windows 3.0 ReadComm queue count");
        (void)rdcu_comd_trmcom(&d, 0);
    }
    locked();
}

static unsigned switch_events[5], switch_values[5], switch_count;

static void switch_trace(unsigned event, unsigned value)
{
    if (switch_count < sizeof(switch_events) / sizeof(switch_events[0])) {
        switch_events[switch_count] = event;
        switch_values[switch_count] = value;
    }
    switch_count++;
}

static void watch_open_trace(void)
{
    switch_count = 0;
    d.host.switch_trace = switch_trace;
    d.host.settings_trace = host_settings_trace;
    settings_log_len = 0;
    settings_log[0] = 0;
}

static void expect_open_traces(const char *codes)
{
    char message[40];
    unsigned i, count = (unsigned)strlen(codes);
    int match = switch_count == count;

    for (i = 0; i < count; i++)
        match = match && switch_events[i] == 'o' &&
                switch_values[i] == (unsigned char)codes[i];
    sprintf(message, "open emits trace %s", codes);
    check(match, message);
    switch_count = 0;
}

static void usb_small_user_queues(void)
{
    static const struct usb_reply success[] = {TAKE, STAGE, OPEN_ACK, RELEASE};
    unsigned mode;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        usb_script(mode, success, 4);
        /* Stock Windows 3.1's initial DCB in the comparison capture. */
        memset(&dcb, 0, sizeof(dcb));
        dcb.BaudRate = 9600;
        dcb.ByteSize = 7;
        dcb.Parity = 2;
        dcb.fBinary = 1;
        dcb.XonLim = dcb.XoffLim = 10;
        check(rdcu_comd_suspend(&d) && rdcu_comd_reactivate(&d) && !usb.next,
              "empty switch leaves the USB transport idle");
        check(queues(0, 16) == 0 && rdcu_comd_inicom(&d, 0, &dcb) == 0,
              "USB opens with 16-byte USER queues and the stock DCB");
        check(d.uart[0].cq.rxsize == 16 && d.uart[0].cq.txsize == 16 &&
              usb.sent[1].user_rx_capacity == 16 && usb.sent[1].user_rx_free == 16 &&
              usb.sent[1].xon_lim == 10 && usb.sent[1].xoff_lim == 10 &&
              usb.sent[1].baud == 9600 && usb.sent[1].data_bits == 7 &&
              usb.sent[1].parity == 2 && !usb.sent[1].flow,
              "USB settings preserve the small USER queues and stock DCB");
        check(rdcu_comd_trmcom(&d, 0) == 0 && usb.next == 4,
              "USB closes after the small queue open");
        locked();
    }
}

static void usb_open_stale_failure(void)
{
    static const struct usb_reply replies[] = {
        TAKE,
        {0, 0, 0, 0, 65535, 65534, 254, 255, RDCU_SERXFER_GATE_SETTINGS_FAILED, 0},
        STAGE,
        {0, 0, 0, 0, 0, 65535, 254, 255, RDCU_SERXFER_GATE_SETTINGS_FAILED, 0},
        OPEN_ACK, RELEASE
    };
    unsigned mode;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        usb_script(mode, replies, sizeof(replies) / sizeof(replies[0]));
        if (rdcu_comd_inicom(&d, 0, &dcb) != 0) {
            check(0, "open retries past stale settings failure");
            locked();
            continue;
        }
        check(usb.next == 5 && usb.sent[1].baud && usb.sent[2].baud &&
              !usb.sent[3].baud && !usb.sent[4].baud,
              "open retries past stale settings failure");
        check(rdcu_comd_trmcom(&d, 0) == 0 && usb.next == 6,
              "recovered open releases its token");
        locked();
    }
}

static void usb_open_failed_mapping(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, RELEASE,
        TAKE, STAGE, OPEN_ACK, RELEASE,
        TAKE,
        {0, 0, 0, 0, 17, 17, 0, 0, RDCU_SERXFER_GATE_SETTINGS_FAILED, 0},
        RELEASE,
        TAKE, STAGE, OPEN_ACK, RELEASE
    };
    unsigned mode;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        unsigned long start;

        usb_script(mode, steps, sizeof(steps) / sizeof(steps[0]));
        watch_open_trace();
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0 &&
              rdcu_comd_trmcom(&d, 0) == 0, "ordinary USB open and close");
        check(!switch_count, "ordinary USB open emits no remap trace");
        expect_open_traces("");
        check(queues(0, 8) == 0 && rdcu_comd_inicom(&d, 0, &dcb) == 0 &&
              rdcu_comd_trmcom(&d, 0) == 0, "USB reopens after an ordinary close");
        expect_open_traces("");
        check(queues(0, 8) == 0, "queue the hard class-open refusal");
        start = hw.now;
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) && usb.next == 11 &&
              hw.now - start < COMD_USB_OPEN_MS && switch_count == 2 &&
              switch_events[0] == 'o' && switch_values[0] == 'N' &&
              switch_events[1] == 'N' && switch_values[1] == 0x20,
              "hard class-open refusal traces N before settings are staged");
        switch_count = 0;
        check(queues(0, 8) == 0 && rdcu_comd_inicom(&d, 0, &dcb) == 0 &&
              rdcu_comd_trmcom(&d, 0) == 0 && usb.next == 15,
              "USB reopens after unmapping on failure");
        expect_open_traces("m");
        locked();
    }
}

static void usb_open_failed_after_staging(void)
{
    static const struct usb_reply steps[] = {
        TAKE, STAGE, OPEN_ACK, RELEASE,
        TAKE, STAGE, OPEN_ACK, RELEASE,
        TAKE, STAGE,
        {0, 0, 0, 0, 0, 0, 0, 0, RDCU_SERXFER_GATE_SETTINGS_FAILED, 0},
        RELEASE,
        TAKE, STAGE, OPEN_ACK, RELEASE
    };
    unsigned mode;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++) {
        unsigned long start;

        usb_script(mode, steps, sizeof(steps) / sizeof(steps[0]));
        watch_open_trace();
        check(rdcu_comd_inicom(&d, 0, &dcb) == 0 &&
              rdcu_comd_trmcom(&d, 0) == 0, "ordinary USB open and close (staged-then-failed run)");
        check(!switch_count, "ordinary USB open emits no remap trace");
        expect_open_traces("");
        check(queues(0, 8) == 0 && rdcu_comd_inicom(&d, 0, &dcb) == 0 &&
              rdcu_comd_trmcom(&d, 0) == 0, "USB reopens after an ordinary close");
        expect_open_traces("");
        check(queues(0, 8) == 0, "queue the hard class-open refusal");
        start = hw.now;
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) && usb.next == 12 &&
              hw.now - start < COMD_USB_OPEN_MS && switch_count == 2 &&
              switch_events[0] == 'o' && switch_values[0] == 'N' &&
              switch_events[1] == 'N' && switch_values[1] == 0x20,
              "hard class-open refusal staged then settings-failed as the shell answers it traces N");
        switch_count = 0;
        check(queues(0, 8) == 0 && rdcu_comd_inicom(&d, 0, &dcb) == 0 &&
              rdcu_comd_trmcom(&d, 0) == 0 && usb.next == 16,
              "USB reopens after unmapping on failure");
        expect_open_traces("m");
        locked();
    }
}

static void usb_open_trace_sites(void)
{
    static const struct usb_reply take_failures[][2] = {
        {{1, RDCU_E_BUSY, USB_REPLY_AX, 0, 0, 0, 0, 0, 0, 0}, RELEASE},
        {{1, RDCU_E_NODEV, 0, 0, 0, 0, 0, 0, 0, 0}, RELEASE},
        {{1, 0, USB_REPLY_WRONG_GENERATION, 0, 0, 0, 0, 0, 3, 0}, RELEASE},
        {TAKE, RELEASE},
        {{1, 0, 0, 0, 0, 0, 0, 0, 1, 0}, RELEASE}
    };
    static const struct usb_reply stage_failures[][3] = {
        {TAKE, {0, RDCU_E_BUSY, USB_REPLY_AX, 0, 0, 0, 0, 0, 0, 0}, RELEASE},
        {TAKE, {0, 0, 0, COMD_USB_OPEN_MS, 0, 0, 0, 0, 0, 0}, RELEASE},
        {TAKE, {0, RDCU_E_BADARG, 0, 0, 0, 0, 0, 0, 0, 0}, RELEASE},
        {TAKE, {0, RDCU_E_IO, USB_REPLY_LOST, 0, 0, 0, 0, 0, 0, 0}, RELEASE},
        {TAKE, {0, 0, USB_REPLY_BAD_LENGTH, 0, 0, 0, 0, 0, 0, 0}, RELEASE},
        {TAKE, {0, 0, USB_REPLY_WRONG_TOKEN, 0, 0, 0, 0, 0, 0, 0}, RELEASE},
        {TAKE, {0, 0, 0, 0, 17, 17, 0, 0, RDCU_SERXFER_GATE_SETTINGS_FAILED,
                RDCU_SERXFER_WORK_STAGED}, RELEASE}
    };
    static const struct usb_reply staged_failure[] = {
        TAKE, STAGE,
        {0, 0, 0, 0, 0, 0, 0, 0, RDCU_SERXFER_GATE_SETTINGS_FAILED, 0}, RELEASE
    };
    static const unsigned settings_detail[] = {RDCU_E_BADARG, 0x0f, 0, 0x10, 0x20};
    static const struct usb_reply deadline[] = {
        {1, 0, 0, COMD_USB_OPEN_MS, 0, 0, 0, 0, 3, 0}, RELEASE
    };
    static const struct usb_reply release[] = {RELEASE};
    static const struct usb_reply success[] = {TAKE, STAGE, OPEN_ACK, RELEASE};
    struct rdcu_comd_port *p = &d.uart[0];
    static const int ports_status[] = {RDCU_E_BUSY, RDCU_E_AWAY, RDCU_E_NODEV};
    char traces[] = "H";
    unsigned i;

    for (i = 0; i < 9; i++) {
        usb_setup(RDCU_COMD_STANDARD);
        if (i == 0)
            hw.flags = 0;
        else if (i == 1)
            usb.no_stage = 1;
        else if (i == 2)
            usb.public_block[0x10 + RDCU_PB_STATE] = RDCU_ST_WINDOWS;
        else if (i < 6) {
            usb.ax_only = 1;
            usb.status = ports_status[i - 3];
        } else if (i == 6)
            usb.length = 1;
        else if (i == 7)
            usb.length = 0;
        watch_open_trace();
        check(rdcu_comd_inicom(&d, RDCU_COMD_UARTS, &dcb) == IE(HARDWARE),
              "trace each unsuccessful refresh");
        traces[0] = (char)('a' + i);
        expect_open_traces(traces);
        if (i == 0) {
            check(!hw.flags, "refresh refusal preserves a clear IF");
            hw.flags = COMD_IF;
        }
        locked();
    }

    for (i = 0; i < 5; i++) {
        usb_script(RDCU_COMD_REAL, take_failures[i], i < 3 ? 1 : 2);
        if (i == 3)
            usb.movement[0].taken = 1;
        watch_open_trace();
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE), "trace TAKE failure");
        traces[0] = (char)('H' + i);
        expect_open_traces(traces);
        locked();
    }
    for (i = 0; i < sizeof(stage_failures) / sizeof(stage_failures[0]); i++) {
        usb_script(RDCU_COMD_REAL, stage_failures[i], 3);
        watch_open_trace();
        check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE), "trace settings failure");
        if (i >= 2) {
            check(switch_count == 2 && switch_events[1] == 'N' &&
                  switch_values[1] == settings_detail[i - 2],
                  "settings trace identifies the refusal and interface status");
            if (switch_count == 2)
                switch_count--;
        }
        traces[0] = "MON"[i < 2 ? i : 2];
        expect_open_traces(traces);
        check(usb.next == 3, "settings refusal releases the acquired token");
        check(!strcmp(settings_log, i == 6 ? "RDCUCOMM switch D 144 531 59 30\r\n" : ""),
              "only SETTINGS_FAILED emits one numeric settings line");
        locked();
    }
    usb_script(RDCU_COMD_REAL, staged_failure, 4);
    watch_open_trace();
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE) && usb.next == 4 &&
          !usb.sent[2].baud && switch_count == 2 && switch_values[1] == 0x20 &&
          !strcmp(settings_log, "RDCUCOMM switch D 144 531 59 30\r\n"),
          "settings refusal after staging traces the settings from the earlier frame");
    locked();

    usb_script(RDCU_COMD_REAL, deadline, 2);
    watch_open_trace();
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE), "trace expired stage budget");
    expect_open_traces("P");
    locked();

    usb_script(RDCU_COMD_STANDARD, 0, 0);
    task_reset();
    watch_open_trace();
    check(usb_open(&d, 0, 0, &dcb) == IE(HARDWARE), "trace invalid USB open target");
    expect_open_traces("A");
    d.host.task_open = suspend_usb_at_start;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE), "trace suspend during open");
    expect_open_traces("B");
    locked();

    usb_script(RDCU_COMD_STANDARD, 0, 0);
    task_reset();
    d.host.task_open = replace_usb_queue_at_start;
    watch_open_trace();
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE), "trace replaced queue during open");
    expect_open_traces("C");
    locked();

    for (i = 0; i < 3; i++) {
        usb_script(RDCU_COMD_REAL, 0, 0);
        if (i < 2)
            check(comd_usb_refresh(&d, 0) >= 0, "map before frame reservation");
        if (i == 0)
            hw.flags = 0;
        d.usb.busy = i == 1;
        watch_open_trace();
        check(usb_open(&d, p, 0, &dcb) == IE(HARDWARE), "trace unavailable frame reservation");
        traces[0] = (char)('j' + i);
        expect_open_traces(traces);
        if (i == 0) {
            check(!hw.flags, "open reservation refusal preserves a clear IF");
            hw.flags = COMD_IF;
        }
        locked();
    }
    check(!queues(0, 8), "restore queues for the next attempt");
    d.usb.busy = 1;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE), "trace occupied frame at INICOM");
    expect_open_traces("b");
    check(queues(0, 8) == (int)RDCU_COMD_INVALID, "trace occupied frame at SETQUE");
    expect_open_traces("D");
    d.usb.busy = 0;
    d.usb.root_psp = 0;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE), "trace missing root PSP");
    expect_open_traces("E");
    locked();

    usb_script(RDCU_COMD_REAL, 0, 0);
    task_reset();
    task.fail_open = 1;
    watch_open_trace();
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE), "trace helper start failure");
    expect_open_traces("G");
    locked();

    usb_setup(RDCU_COMD_STANDARD);
    d.host.win31 = 0;
    watch_open_trace();
    check(rdcu_comd_inicom(&d, RDCU_COMD_UARTS, &dcb) == IE(HARDWARE),
          "trace Windows 3.0 standard-mode refusal");
    expect_open_traces("Q");
    check(rdcu_comd_setque(&d, RDCU_COMD_UARTS, 0) == (int)RDCU_COMD_INVALID,
          "trace Windows 3.0 standard-mode SETQUE refusal");
    expect_open_traces("Q");
    hw.irq[0] = 0;
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE),
          "trace a failed UART open when USB discovery was skipped");
    expect_open_traces("T");
    locked();

    usb_script(RDCU_COMD_REAL, release, 1);
    check(comd_usb_refresh(&d, 0) >= 0, "map the retired token transport");
    p->usb_slot = 3;
    p->usb_token = USB_TEST_TOKEN;
    usb_retire(&d, p);
    usb.frozen_release = 10;
    watch_open_trace();
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE), "trace pending release at INICOM");
    expect_open_traces("R");
    check(queues(0, 8) == IE(HARDWARE), "trace pending release at SETQUE");
    expect_open_traces("V");
    locked();

    usb_script(RDCU_COMD_REAL, 0, 0);
    usb.no_stage = 1;
    hw.irq[0] = 0;
    watch_open_trace();
    check(rdcu_comd_inicom(&d, RDCU_COMD_UARTS, &dcb) == IE(HARDWARE),
          "trace unassigned USB COM");
    expect_open_traces("b");
    d.usb.installation = 0;
    d.usb.assignments = 2; /* Rediscovery clears the old USB COM1 assignment. */
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(HARDWARE), "trace a failed UART fallback");
    expect_open_traces("b");
    d.host.usb_interrupt = 0;
    check(rdcu_comd_inicom(&d, RDCU_COMD_UARTS, &dcb) == IE(BADID), "trace BADID");
    expect_open_traces("o");
    hw.usb = 0;
    check(queues(0, 8) == IE(HARDWARE), "trace missing USB SETQUE target");
    expect_open_traces("U");
    locked();

    usb_setup(RDCU_COMD_STANDARD);
    check(comd_usb_refresh(&d, 0) >= 0, "map before the first refused open");
    watch_open_trace();
    check(rdcu_comd_inicom(&d, 0, &dcb) == IE(MEMORY), "trace missing USER queues at open");
    expect_open_traces("W");
    check(!d.usb.segment && !d.usb.selector, "the first refusal drops the mapping");
    check(!queues(0, 8), "give the open valid buffers");
    check(rdcu_comd_inicom(&d, 0, 0) == IE(DEFAULT), "trace missing DCB at open");
    expect_open_traces("mX");
    hw.usb = 0;
    check(rdcu_comd_setque(&d, 0, 0) == IE(MEMORY), "trace missing SETQUE buffers");
    expect_open_traces("Y");
    locked();

    usb_script(RDCU_COMD_REAL, success, 4);
    check(!rdcu_comd_inicom(&d, 0, &dcb), "open before replacing the queues");
    watch_open_trace();
    check(queues(0, 1) == 0, "SETQUE takes a capacity below the receive limits");
    expect_open_traces("");
    check(!rdcu_comd_trmcom(&d, 0), "close after tracing SETQUE");
    locked();
}

static void usb_suspend_with_if_clear(void)
{
    static const struct usb_reply accepted[] = {
        TAKE, STAGE, OPEN_ACK, LEASE_OK, LEASE_OK, RELEASE
    };
    static const struct usb_reply refused[] = {
        TAKE, STAGE, OPEN_ACK, LEASE_BUSY(0), LEASE_BUSY(0), LEASE_BUSY(0), RELEASE
    };
    unsigned mode, policy;

    for (mode = RDCU_COMD_REAL; mode <= RDCU_COMD_STANDARD; mode++)
        for (policy = 0; policy < 2; policy++) {
            const struct usb_reply *steps = policy ? refused : accepted;

            usb_script(mode, steps, policy ? 7 : 6);
            task_reset();
            check(!rdcu_comd_inicom(&d, 0, &dcb), "open before task switch with IF clear");
            switch_count = 0;
            d.host.switch_trace = switch_trace;
            hw.flags = 0;
            if (policy) {
                usb.guarded_script = 1;
                check(!rdcu_comd_suspend(&d) && usb.next == 6 && !hw.flags &&
                      !d.suspended && !usb.held[3], "refused HOLD rolls back and restores IF");
                check(switch_count == 5 && switch_events[0] == 'S' && switch_values[0] == mode &&
                      switch_events[1] == 'B' && switch_values[1] == COMD_SWITCH_REFUSED &&
                      switch_events[2] == 'R' && switch_values[2] == mode &&
                      switch_events[3] == 'r' && switch_values[3] == 1 &&
                      switch_events[4] == 's' && switch_values[4] == 0,
                      "switch trace reports the refused HOLD and rollback result");
            } else {
                usb.nested_reactivate = 1;
                check(rdcu_comd_suspend(&d) && usb.next == 4 && !hw.flags &&
                      !usb.nested_reactivate && d.suspended && usb.held[3] &&
                      d.uart[0].usb_held == COMD_USB_HOLD_CONFIRMED,
                      "IF-clear suspend obtains the DOS hold despite nested reactivate");
                if (d.suspended) {
                    check(!rdcu_comd_write(&d, 0, "x", 1) && usb.next == 4,
                          "suspended Windows cannot submit bytes under the held token");
                    check(rdcu_comd_reactivate(&d) && usb.next == 5 && !hw.flags &&
                          !d.suspended && !usb.held[3], "IF-clear reactivate renews and restores IF");
                }
            }
            hw.flags = COMD_IF;
            if (usb.next == (policy ? 6 : 5))
                check(!rdcu_comd_trmcom(&d, 0), "close after IF-clear switch entry");
            locked();
        }
}

int main(void)
{
    usb_early_refusal_detaches_queues();
    usb_open_after_switch();
    usb_open_after_refusal();
    usb_frozen_release();
    usb_refused_open_preserves_replacement();
    usb_win30_limits();
    usb_win30_reopen_rx();
    usb_suspend_with_if_clear();
    usb_small_user_queues();
    usb_open_stale_failure();
    usb_open_failed_mapping();
    usb_open_failed_after_staging();
    usb_open_trace_sites();
    bad_ids();
    discovery();
    usb_row_boundary();
    usb_discovery();
    usb_assignment_lifetime();
    usb_open_gates();
    usb_open_clocks();
    usb_open_session();
    usb_open_validation();
    usb_control_session();
    usb_data_session();
    usb_task_session();
    task_claim_during_shutdown();
    shared_printer_wake(0);
    shared_printer_wake(1);
    shared_printer_budget(0);
    shared_printer_budget(1);
    printer_endpoint_lost();
    printer_open_during_usb_close();
    printer_open_overlap();
    task_endpoint_recovery();
    task_session_end();
    task_endpoint_unavailable();
    task_lost_during_check();
    task_start_and_stop();
    task_notification_rearm();
    usb_task_transmit();
    usb_task_win30();
    usb_task_cleanup();
    usb_switch_lifecycle();
    usb_queue_close_lifecycle();
    usb_retake_lifecycle();
    usb_retake_failures();
    usb_cleanup_bounds();
    usb_close_drain_cases();
    usb_uncertain_hold();
    usb_deferred_hold_failure();
    usb_transient_retake();
    usb_setque_notification();
    usb_removal();
    usb_purge_channels();
    usb_purge_retries();
    usb_purge_with_failed_settings();
    usb_initialize_channels();
    usb_parity_channels();
    usb_invalid_movement();
    never_opened_ids();
    usb_output_completion();
    usb_held_output();
    usb_rx_overflow();
    usb_settings_after_refusal();
    usb_watermarks();
    usb_take_recovery();
    usb_break_retry();
    open_ownership();
    exports();
    switching();
    win30_parity();
    expired_ids();
    close_event_snapshot();
    closed_win31_queries();
    block_io();
    block_notifications();
    rejected_close_rx();
    close_rx_flow();
    close_saved_software_flow(1);
    close_saved_software_flow(0);
    close_queued_xoff();
    partial_suspend();
    mixed_suspend();
    handoff_timeouts();
    draining();
    notification_rearm();
    frozen_timer();
    bios_clock();
    shutdown();
    printf("comdmodel: %u checks, %u failures\n", checks, failures);
    return failures ? 1 : 0;
}
