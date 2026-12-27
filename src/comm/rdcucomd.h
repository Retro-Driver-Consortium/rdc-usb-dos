/* rdcucomd.h - portable COMM dispatch (design record 0016, step 7e).
   Written new in rdc-usb-dos from the Windows 3.1 DDK COMM interface. */
#ifndef RDCUCOMD_H
#define RDCUCOMD_H

#include "rdcucomu.h"

#define RDCU_COMD_UARTS      4
#define RDCU_COMD_COMS       9
#define RDCU_COMD_LPT_FIRST  0x80
#define RDCU_COMD_LPT_LAST   0x82

#define RDCU_COMD_REAL       0
#define RDCU_COMD_STANDARD   1
#define RDCU_COMD_ENHANCED   2

#define RDCU_COMD_RESETDEV   7
#define RDCU_COMD_GETMAXLPT  8
#define RDCU_COMD_GETMAXCOM  9
#define RDCU_COMD_GETBASEIRQ 10

#define RDCU_COMD_INVALID    0x8000u
#define RDCU_COMD_CLOSE_TIMEOUT (-2)
#define RDCU_COMD_BIOS_SKIPPED   (-2)

/* Vector install flag above the saved PIC mask byte (rdcucomi.asm). */
#define RDCU_COMD_PROBE_HELD 0x100

/* DPMI 0.9, INT 31h function 0300h. The high register words stay zero
   on entry. The real-mode bridge uses the same low-word fields. */
struct rdcu_comd_rm {
    unsigned short di, di_hi, si, si_hi, bp, bp_hi, reserved[2];
    unsigned short bx, bx_hi, dx, dx_hi, cx, cx_hi, ax, ax_hi;
    unsigned short flags, es, ds, fs, gs, ip, cs, sp, ss;
};
typedef char rdcu_comd_rm_bytes[sizeof(struct rdcu_comd_rm) == 50 ? 1 : -1];

struct rdcu_comd_usb {
    struct rdcu_comd_rm regs;
    struct rdcu_cq_dcb settings;
    unsigned long installation;
    unsigned id, version, segment, selector, assignments;
    unsigned root_psp;
    unsigned char busy, ax_busy, failed_mapping;
};

struct rdcu_comd;

#define COMD_LPT_TURN_BYTES 256

enum rdcu_comd_usb_limit {
    RDCU_COMD_USB_AVAILABLE,
    RDCU_COMD_USB_NO_DPMI
};

struct rdcu_comd_settings_trace {
    unsigned long baud100;
    unsigned bits, parity, stop, flow, modem;
};

struct rdcu_comd_host {
    struct rdcu_ur_io io;
    unsigned mode;
    unsigned char win31, ps2;
    /* Milliseconds, independent of the SYSTEM timer. Called excluded
       from task, timer and UART IRQ paths. */
    unsigned long (*now)(void *ctx);
    /* [386Enh]; return true if present, including an explicit zero. */
    int (*setting)(void *ctx, const char *name, unsigned *value);
    unsigned (*bios_base)(void *ctx, unsigned id);
    /* Optional assignment lookup, including USB ports with no device.
       A USB assignment wins over a UART of the same COM number. */
    int (*usb_id)(void *ctx, unsigned id);
    /* Task-only DOS transport. Interrupt returns false on transport failure.
       Descriptor returns an owned selector for function 0, a DPMI shared
       alias for the real segment in the second argument for function 2,
       or success for functions 1, 7 and 8. Memory addresses offset zero. */
    int (*usb_interrupt)(void *ctx, int simulated, struct rdcu_comd_rm *regs);
    unsigned (*usb_descriptor)(void *ctx, unsigned fn, unsigned selector,
                               unsigned long value);
    unsigned char RDCU_CQ_FAR *(*usb_memory)(void *ctx, unsigned address);
    /* Optional ownership check for Windows' mouse and enhanced-mode VCD.
       Return true when this UART may be touched. */
    int (*uart_available)(void *ctx, unsigned id, unsigned base);
    /* Optional task-context check at the first install on a line.
       If the line is already unmasked, the host must ensure that the
       previous handler acknowledges every delivered IRQ, including
       when it finds no work. Return 0 to refuse. A null line_ok trusts
       the host to meet this precondition. The step 7e guest readings
       verify it in standard and 386 enhanced mode with a serial mouse
       driver sharing the IRQ. They check that the PIC in-service bit
       clears after delivery, including when only RDC claims the IRQ
       (design record 0016, section 13.3.1). */
    int (*line_ok)(void *ctx, unsigned irq);
    /* Task context with exclusion released and the UART quiet. Return 1
       on success and 0 with no change on rejection. In standard mode
       through_dos selects the DOS vector service that DOSX intercepts.
       Real mode needs only real addresses. PIC ownership (including
       sharing and the cascade) follows rdcucomi.asm. On a probe install,
       keep the line masked and save its original mask bit from probe_mask. */
    int (*vector)(void *ctx, int install, int through_dos,
                  struct rdcu_ur RDCU_CQ_FAR *ur, unsigned probe_mask);
    /* Task-only unload. All RDC interrupt sources are gated. Restore every
       installed vector and PIC mask from the host's hook table. */
    void (*detach_uarts)(void *ctx);
    /* Task-only INT 17h seam with queue exclusion released. At masked
       admission, check the pinned reservation identified by DX and any
       supplied deadline against the host clock.
       Return AH, -1 on transport failure, or BIOS_SKIPPED before entry. */
    int (*printer_bios)(void *ctx, unsigned fn, unsigned byte, unsigned dx,
                       const unsigned long *deadline);
    /* These save and restore the caller's interrupt state. */
    unsigned (*enter)(void *ctx);
    void (*leave)(void *ctx, unsigned flags);
    /* PostMessage seam, outside queue exclusion. Return post success. */
    int (*notify)(void *ctx, unsigned id, unsigned window, unsigned cause);
    void (*switch_trace)(unsigned event, unsigned value);
    void (*settings_trace)(const struct rdcu_comd_settings_trace *sent);
    /* Task starts a separate endpoint. SYSTEM can only post a wake.
       Stop runs in task context after the registration is invalidated. */
    unsigned (*task_open)(void *ctx, unsigned long RDCU_CQ_FAR *serial);
    int (*task_check)(void *ctx, unsigned window, unsigned long serial);
    void (*task_yield)(void *ctx);
    void (*task_retire)(void *ctx, unsigned window, unsigned long serial);
    int (*task_post)(void *ctx, unsigned window, unsigned long serial,
                     unsigned wake, int stop);
    /* Optional bounded LPT service. Bit 0 selects LPT1. The start is
       shared with USB service. Return true for a budget continuation. */
    int (*task_printer)(struct rdcu_comd *d, unsigned ports, unsigned long start);
    unsigned char task_notify;
};

/* IBMSETUP.ASM, SETQUE: USER passes pointer/count pairs. */
#pragma pack(push, 1)
struct rdcu_comd_queues {
    rdcu_cq_ptr rx;
    unsigned short rxsize;
    rdcu_cq_ptr tx;
    unsigned short txsize;
};
#pragma pack(pop)

/* IBMCOM.INC: applications address MSRShadow relative to EvtWord. */
struct rdcu_comd_events {
    unsigned short word;
    unsigned char reserved[33];
    unsigned char modem;
};
typedef char rdcu_comd_modem_at_35[
    offsetof(struct rdcu_comd_events, modem) == 35 ? 1 : -1];

struct rdcu_comd_port {
    struct rdcu_ur ur;
    struct rdcu_cq cq;
    struct rdcu_comd_events events;
    unsigned window;
    unsigned char open, hooked, closing, paused;
    unsigned char dos_ier, retaken, closed;
    unsigned char printer_busy, printer_unsent, printer_failed, printer_ended;
    unsigned queue_version;
    unsigned long printer_start, printer_end;   /* a run of SNDCOM calls */
    unsigned long usb_token;
    unsigned usb_count, usb_break_count;
    unsigned long usb_remote_tx;
    unsigned char usb_channels[8], usb_seen, usb_tx_active;
    unsigned char usb_break_pending, usb_break_applied;
    unsigned char usb_slot, usb_opened, usb_ended, task_busy;
    unsigned char usb_held, usb_retries;
    unsigned long usb_retry_start;
};

struct rdcu_comd {
    struct rdcu_comd_host host;
    struct rdcu_comd_port uart[RDCU_COMD_UARTS];
    struct rdcu_comd_port lpt[RDCU_COMD_LPT_LAST - RDCU_COMD_LPT_FIRST + 1];
    char lpt_tx[RDCU_COMD_LPT_LAST - RDCU_COMD_LPT_FIRST + 1]
               [COMD_LPT_TURN_BYTES];
    struct rdcu_comd_port usb_extra[RDCU_COMD_COMS - RDCU_COMD_UARTS];
    struct rdcu_comd_usb usb;
    unsigned char suspended, switching, printer_active, printer_opening;
    unsigned task_window, task_mask, task_cursor, task_wake, task_printer_kick;
    unsigned long task_serial;
    unsigned char task_posted, task_age, task_running, task_starting, task_more;
    /* Scratch for serialized task calls. IRQ and timer do not use it. */
    unsigned setting;
    struct rdcu_cq_dcb settings;
    struct rdcu_cq_comstat status;
    struct rdcu_cq_rx_flow receive_flow;
    unsigned char byte;
};

/* Host admission with IRQs masked, using the saved flags and pinned DX. */
int rdcu_comd_printer_admit(struct rdcu_comd *d, unsigned flags, unsigned dx,
                            const unsigned long *deadline);

struct rdcu_comd_clock {
    unsigned long tick, ms;
};

/* Advance a BIOS clock initialized to zero. A backward change outside
   the midnight window rebases the tick without advancing time. */
unsigned long rdcu_comd_clock_update(struct rdcu_comd_clock *clock,
                                     unsigned long tick);

/* Initialize resident state before installing a timer or IRQ. Export
   calls and mode changes are serialized in task context by the caller.
   The timer and ISR may interrupt them. Returned addresses stay fixed. */
enum rdcu_comd_usb_limit rdcu_comd_usb_limit(const struct rdcu_comd_host *host);
void rdcu_comd_init(struct rdcu_comd *d, const struct rdcu_comd_host *host);
int rdcu_comd_inicom(struct rdcu_comd *d, unsigned id,
                     const struct rdcu_cq_dcb RDCU_CQ_FAR *dcb);
int rdcu_comd_setcom(struct rdcu_comd *d, unsigned id,
                     const struct rdcu_cq_dcb RDCU_CQ_FAR *dcb);
int rdcu_comd_setque(struct rdcu_comd *d, unsigned id,
                     const struct rdcu_comd_queues RDCU_CQ_FAR *queues);
int rdcu_comd_reccom(struct rdcu_comd *d, unsigned id);
int rdcu_comd_sndcom(struct rdcu_comd *d, unsigned id, unsigned char byte);
int rdcu_comd_ctx(struct rdcu_comd *d, unsigned id, unsigned char byte);
int rdcu_comd_trmcom(struct rdcu_comd *d, unsigned id);
unsigned rdcu_comd_stacom(struct rdcu_comd *d, unsigned id,
                          struct rdcu_cq_comstat RDCU_CQ_FAR *status);
/* cextfcn returns the Windows DX:AX pair, including on GETBASEIRQ. */
unsigned long rdcu_comd_cextfcn(struct rdcu_comd *d, unsigned id, int fcn);
int rdcu_comd_cflush(struct rdcu_comd *d, unsigned id, int queue);
struct rdcu_comd_events RDCU_CQ_FAR *rdcu_comd_cevt(
    struct rdcu_comd *d, unsigned id, unsigned mask);
unsigned rdcu_comd_cevtget(struct rdcu_comd *d, unsigned id, unsigned mask);
int rdcu_comd_csetbrk(struct rdcu_comd *d, unsigned id);
int rdcu_comd_cclrbrk(struct rdcu_comd *d, unsigned id);
struct rdcu_cq_dcb RDCU_CQ_FAR *rdcu_comd_getdcb(struct rdcu_comd *d, unsigned id);
unsigned rdcu_comd_write(struct rdcu_comd *d, unsigned id,
                         const char RDCU_CQ_FAR *bytes, unsigned count);
unsigned rdcu_comd_read(struct rdcu_comd *d, unsigned id, rdcu_cq_ptr bytes,
                        unsigned count);
int rdcu_comd_enable(struct rdcu_comd *d, unsigned id, unsigned window,
                     unsigned in_trigger, unsigned out_trigger);
/* Return 1 on completion (including a mode with nothing to do), 0
   on a drain timeout or vector rejection. A failed retake can be retried. */
int rdcu_comd_suspend(struct rdcu_comd *d);
int rdcu_comd_reactivate(struct rdcu_comd *d);
/* Unload only: suppress notification and restore ownership without a drain. */
void rdcu_comd_shutdown(struct rdcu_comd *d, int system_exit);
void rdcu_comd_tick(struct rdcu_comd *d);
int rdcu_comd_task_live(struct rdcu_comd *d, unsigned window, unsigned long serial);
int rdcu_comd_task_lost(struct rdcu_comd *d, unsigned window, unsigned long serial);
int rdcu_comd_task_ack(struct rdcu_comd *d, unsigned window, unsigned long serial,
                      unsigned wake);
int rdcu_comd_task_turn(struct rdcu_comd *d, unsigned window, unsigned long serial,
                       unsigned wake);
/* One turn from the task-side scheduler, never from the SYSTEM callback. */
int rdcu_comd_printer_turn(struct rdcu_comd *d, unsigned ports, unsigned long start);
/* Called by the far NASM service wrapper with interrupts already off.
   Only updates resident state; notification delivery is deferred. */
int rdcu_comd_service(struct rdcu_comd *d, struct rdcu_ur RDCU_CQ_FAR *ur);
#endif
