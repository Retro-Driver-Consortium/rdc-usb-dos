/* /IRQ on exclusive lines for the Win386 host, record 0010, sections 20.3
 * and 22.4. Written new in rdc-usb-dos. */
#ifndef RDCUVIRQ_H
#define RDCUVIRQ_H

#include "rdcuvsvc.h"

#define RDCU_IRQ_LINES 16
/* Fixed limits, checked in the handler (record 0010, section 22.4). A line
 * over one is masked and its controllers are polled.
 * Dispatches in a row that no controller claimed. Far under DOS's 2,000:
 * Windows 3.1's VPICD enables interrupts after the hardware procedure returns
 * with its frame still on the ring 0 stack, so a line that stays asserted
 * nests one frame a dispatch until it is masked. */
#define RDCU_IRQ_UNCLAIMED 8UL
/* Dispatches without one poll pass between them: the line starves the pump. */
#define RDCU_IRQ_BURST 20000UL

/* VPICD's services, src/win386/rdcuvmm.asm (Windows 3.1 DDK, VPICD.INC and
 * VDAG31.TXT).
 * VPICD_Virtualize_IRQ for a descriptor without VPICD_Opt_Can_Share, whose
 * hardware procedure calls rdcu_irq_dispatch with the handle. The handle, or
 * zero for an IRQ that another device has virtualized. Not an asynchronous
 * service: work context. */
extern u32 __cdecl rdcu_vpicd_virtualize(u32 irq);
/* Any context. */
extern void __cdecl rdcu_vpicd_mask(u32 handle);    /* VPICD_Physically_Mask */
extern void __cdecl rdcu_vpicd_unmask(u32 handle);  /* VPICD_Physically_Unmask */
extern void __cdecl rdcu_vpicd_eoi(u32 handle);     /* VPICD_Phys_EOI */

/* Device_Init, after the offer is validated and before any start. Returns the
 * lines that may be virtualized once all their controllers have started. */
u32 rdcu_irq_plan(const volatile RDHO_BLOCK *offer);
/* Clean control, before RdcuCtlStart: the start's mode. A controller on a
 * planned line starts with RDCU_IRQ_LINE behind the virtualized, masked
 * line and its published handler; any other starts with RDCU_IRQ_NONE. */
RDCU_U32 rdcu_irq_start_mode(RDCU_HOST *host, RDCU_CTL *ctl);
/* Work context, right after RdcuCtlStart, before any RdcuCtlClose. */
void rdcu_irq_started(RDCU_HOST *host, RDCU_STATUS status);
/* Work context, after the start published STARTED. */
void rdcu_irq_attach(RDCU_HOST *host, RDCU_CTL *ctl);
/* Clean control: IF enabled, no handler on the stack, serialized with
 * RdcuCtlWork. Connects planned lines and moves controllers of masked lines
 * to polling. Does nothing once a stop is pending. */
void rdcu_irq_reconcile(void);
/* The VPICD hardware procedure, IF clear. Nonzero for an owned dispatch. A line that no
 * mask closes gets no end of interrupt, and USB is ended. */
int __cdecl rdcu_irq_dispatch(u32 handle);
/* Any context, once the stop is terminal. Mask every virtualized line. */
void rdcu_irq_settle(void);
/* The poll path: the interrupt entry while the core is told polled, under
 * the handler's exclusion where the controller has a handler, then deferred. */
void rdcu_irq_poll(RDCU_CTL *ctl);
/* RdcuSvcDeliveryPolled. */
void rdcu_irq_polled(RDCU_HOST *host);
/* Stop control after RdcuCtlDelivery(RDCU_IRQ_NONE) answered RDCU_OK. */
RDCU_STATUS rdcu_irq_disconnect(RDCU_HOST *host);
/* After the last disconnect: nonzero when VPICD gave no line for the controller,
 * or when its line has no handler left and the PIC reads it masked now. The line
 * is owed from the moment VPICD gives it, also where its controllers are polled. */
int rdcu_irq_proved(const RDCU_HOST *host);

#endif
