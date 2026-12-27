/* rdcucomu.h - the UARTs of the Windows 3.x communications driver (design
   record 0016, sections 5.3, 5.7 and 13.3 step 7a).

   Written new in rdc-usb-dos. The Windows 3.1 DDK COMM sample's
   INS8250.INC gives the register offsets and bits, IBMSETUP.ASM's
   SetCom300 and SetCom400 the baud and frame encodings, and IBMINT.ASM's
   InterruptLoop, LineStat, DataAvail, XmitEmpty, FakeXmitEmpty and
   ModemStatus the interrupt and restart rules. */

#ifndef RDCUCOMU_H
#define RDCUCOMU_H

#include <stddef.h>

#include "rdcucomq.h"

#define RDCU_UR_NONE    0
#define RDCU_UR_8250    1
#define RDCU_UR_16450   2
#define RDCU_UR_16550   3
#define RDCU_UR_16550A  4

struct rdcu_ur_io {
    unsigned char (*inb)(void *ctx, unsigned port);
    void (*outb)(void *ctx, unsigned port, unsigned char value);
    void *ctx;
};

/* Start zeroed, then give it the base, IRQ, I/O and an initialized queue.
   The caller serializes all access to the UART and queue against its IRQ
   and timer, including open and close, and owns the PIC and vector. */
struct rdcu_ur {
    /* The shared ISR in rdcucomi.asm sets this byte at offset zero
       when the sweep limit is reached. rdcu_ur_tick drains and rearms it. */
    unsigned char retry_irq;
    unsigned base, irq, type;
    struct rdcu_ur_io io;
    struct rdcu_cq *cq;
    unsigned char win30;              /* Windows 3.0 UART DCB rules */
    /* private */
    unsigned char modem;             /* last MSR read, for cevt */
    unsigned char opened, depth, ier, lcr, mcr;
    unsigned char tx_quiet, tx_byte;
    unsigned char saved_ier, saved_lcr, saved_mcr, saved_fifo;
    unsigned saved_divisor;
};
typedef char rdcu_ur_retry_at_zero[offsetof(struct rdcu_ur, retry_irq) == 0 ? 1 : -1];

/* Return the type and keep it in ur->type. Probe an available port before
   opening. Mask the port's IRQ at the PIC before probing. Account for any
   latched IRQ, including an OUT2 edge, before restoring the PIC mask.
   A zero base or a window outside the 16-bit I/O space does no I/O. */
unsigned rdcu_ur_probe(struct rdcu_ur *ur);

/* Check that IER enables no interrupts without acknowledging UART status. */
int rdcu_ur_idle(struct rdcu_ur *ur);

/* Validate the frame and rate before installing a hook. */
int rdcu_ur_dcbcheck(const struct rdcu_ur *ur, const struct rdcu_cq_dcb *dcb);

/* Open a probed port and apply the DCB before enabling interrupts. fifo
   permits FIFO use on a 16550A. Return 0 or an IE_* answer. */
int rdcu_ur_open(struct rdcu_ur *ur, const struct rdcu_cq_dcb *dcb,
                 int fifo, unsigned long now);
void rdcu_ur_close(struct rdcu_ur *ur);
/* Restore the original registers and leave the modem outputs low. */
void rdcu_ur_close_drop(struct rdcu_ur *ur);
unsigned char rdcu_ur_swap_ier(struct rdcu_ur *ur, unsigned char value);

/* Gate the IRQ before removing its vector. Drop lines only at close.
   Resume after installing the vector, with the current settings. */
void rdcu_ur_pause(struct rdcu_ur *ur, int drop);
/* Cancel a pause before handing the UART back. Its FIFOs stay intact. */
void rdcu_ur_unpause(struct rdcu_ur *ur);
void rdcu_ur_resume(struct rdcu_ur *ur, unsigned long now);
/* Stop refilling hardware TX while the FIFO and shifter drain. */
void rdcu_ur_tx_quiet(struct rdcu_ur *ur, int quiet);
int rdcu_ur_tx_empty(struct rdcu_ur *ur);

/* Apply the DCB to the UART and queue. Invalid settings change neither. */
int rdcu_ur_setdcb(struct rdcu_ur *ur, const struct rdcu_cq_dcb *dcb,
                   unsigned long now);

/* Return 1 if a UART interrupt was serviced, 0 otherwise. */
int rdcu_ur_isr(struct rdcu_ur *ur, unsigned long now);

/* After queue changes, follow its RTS and DTR and restart transmission. */
void rdcu_ur_kick(struct rdcu_ur *ur, unsigned long now);
void rdcu_ur_tick(struct rdcu_ur *ur, unsigned long now);

/* Use the queue's cextfcn and break answers. */
int rdcu_ur_ext(struct rdcu_ur *ur, int fcn, unsigned long now);
int rdcu_ur_break(struct rdcu_ur *ur, int on, unsigned long now);

#endif
