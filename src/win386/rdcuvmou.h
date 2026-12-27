/* System VM mouse callback policy, design record 0010 sections 8.2 and 20.8. */
#ifndef RDCUVMOU_H
#define RDCUVMOU_H

#include "rdcucpu.h"

#define RDCU_MOUSE_TRANSITIONS 16
/* One extra slot for pending motion at the already delivered state. */
#define RDCU_MOUSE_QUEUE_SIZE (RDCU_MOUSE_TRANSITIONS + 1)

typedef struct {
    int x, y, wheel, pan, buttons, absolute;
} RDCU_MOUSE_REPORT;

typedef struct {
    RDCU_MOUSE_REPORT edge, delta;
    u16 absolute_x, absolute_y;
    int absolute;
} RDCU_MOUSE_ENTRY;

typedef struct {
    RDCU_MOUSE_ENTRY entries[RDCU_MOUSE_QUEUE_SIZE];
    unsigned head, count;
    u32 resynchronizations;
    u8 delivered;
    u8 queue_buttons; /* Includes the report being delivered. */
} RDCU_MOUSE_PRODUCER;

/* Scheduler payload. Copy the whole value when posting, even if a previous
   post was cancelled and its numeric ID becomes available again. */
typedef struct {
    u32 id, generation, ownership;
} RDCU_MOUSE_POST;

typedef void (*RDCU_MOUSE_POST_FN)(RDCU_MOUSE_POST post);

enum { RDCU_MOUSE_WINDOWS, RDCU_MOUSE_DOS, RDCU_MOUSE_NO_OWNER };
#define RDCU_MOUSE_EVENT_DELIVERIES 4

typedef struct {
    RDCU_MOUSE_PRODUCER source;
    u32 generation;
    u16 selector, offset;
    int active, release_pending;
    int owner, pending, waiting_for_pm, dispatching;
    u32 event_number, ownership;
    RDCU_MOUSE_POST post;
} RDCU_VMOUSE;

typedef struct {
    void (*save)(void *client);
    u32 (*status)(void *client);
    void (*set_pm)(void *client);
    void (*begin)(void *client);
    void (*call)(void *client, u16 selector, u16 offset,
                 const RDCU_MOUSE_REPORT *report, u8 previous);
    void (*end)(void *client);
    void (*set_v86)(void *client);
    void (*restore)(void *client);
} RDCU_VMOUSE_EXEC;

/* Use only for the System VM. Registration and retirement clear pending input.
   Each posted event carries the generation it was posted for. */
void rdcu_vmouse_register(RDCU_VMOUSE *mouse, u16 selector, u16 offset);
int rdcu_vmouse_current(const RDCU_VMOUSE *mouse, u32 generation);

/* Deliver a pending ownership release before queued reports. A failed PM
   entry leaves the release and reports pending.
   Client services may admit reports, but cannot start a nested delivery. */
int rdcu_vmouse_deliver(RDCU_VMOUSE *mouse, u32 generation,
                        const RDCU_VMOUSE_EXEC *exec, void *client);

/* Zero initialize. Call only in event context, never at hardware interrupt
   time. This keeps reports from arriving between the delivery peek and take.
   The owner serializes queue updates and registration. Client service calls
   run outside those updates. log receives one line per overflow. */
void rdcu_mouse_report(RDCU_MOUSE_PRODUCER *source, const RDCU_MOUSE_REPORT *report,
                       void (*log)(const char *));

/* Layout 1, record 0006 section 3. The first two words belong to DOS. */
typedef struct {
    u16 flags, wheel_control;
    s16 dx, dy;
    s8 wheel;
    u8 buttons, sequence, events;
    u16 x, y;
} RDCU_MOUSE_BLOCK;

typedef struct {
    volatile RDCU_MOUSE_BLOCK *block;
    u32 generation;
} RDCU_MOUSE_MAILBOX;

/* Clear unread reports at a serialized producer boundary. Keep the DOS
   control words and the running sequence counter. */
void rdcu_mouse_clear(volatile RDCU_MOUSE_BLOCK *block);

/* Bind only the validated resident span at Running. The owner serializes
   revocation with writes and supplies VMD ownership and the live offer. */
void rdcu_mouse_bind(RDCU_MOUSE_MAILBOX *mailbox, volatile RDCU_MOUSE_BLOCK *block,
                     u32 generation);
void rdcu_mouse_revoke(RDCU_MOUSE_MAILBOX *mailbox);
int rdcu_mouse_mail(RDCU_MOUSE_MAILBOX *mailbox, u32 generation, int dos_owner,
                    const RDCU_MOUSE_REPORT *report);

enum { OFFER_PENDING, OFFER_PREPARED, OFFER_RUNNING };

typedef struct mouse_offer {
    unsigned phase;
    RDCU_MOUSE_MAILBOX route;
    volatile RDCU_MOUSE_BLOCK *resident;
    u32 generation;
} RDCU_MOUSE_OFFER;

int rdcu_mouse_offer_prepare(RDCU_MOUSE_OFFER *offer, u16 segment, u16 offset,
                             unsigned size, u32 offer_linear, u32 offer_size,
                             u32 dos_base, u32 generation, u32 low, u32 high);
void rdcu_mouse_offer_run(RDCU_MOUSE_OFFER *offer);
void rdcu_mouse_offer_revoke(RDCU_MOUSE_OFFER *offer);
void rdcu_mouse_teardown(RDCU_VMOUSE *mouse);
void rdcu_mouse_interrupt(int *poll_pending);
void rdcu_mouse_owner(RDCU_VMOUSE *mouse, RDCU_MOUSE_MAILBOX *mailbox,
                      int owner, RDCU_MOUSE_POST_FN post);
void rdcu_mouse_input(RDCU_VMOUSE *mouse, RDCU_MOUSE_MAILBOX *mailbox, u32 generation,
                      const RDCU_MOUSE_REPORT *report, void (*log)(const char *),
                      RDCU_MOUSE_POST_FN post);
void rdcu_mouse_dispatch(RDCU_VMOUSE *mouse, RDCU_MOUSE_POST event,
                         const RDCU_VMOUSE_EXEC *exec, void *client, RDCU_MOUSE_POST_FN post);
/* Supply this independently of report arrival after a refused PM entry. */
void rdcu_mouse_pm_eligible(RDCU_VMOUSE *mouse, RDCU_MOUSE_POST_FN post);
int rdcu_mouse_discover(u16 ax, u16 bx, u16 device_id, u16 selector, u16 offset,
                        u16 *es, u16 *di);

typedef struct {
    u16 ax, bx, cx, dx, si, di;
} RDCU_MOUSE_REGS;

int rdcu_mouse_pm_register(RDCU_VMOUSE *mouse, int system_vm, u16 ax, u16 cx, u16 dx);
void rdcu_mouse_callback_regs(const RDCU_MOUSE_REPORT *report, u8 previous,
                              RDCU_MOUSE_REGS *regs);

#ifdef RDCU_WIN386_INPUT
extern RDCU_VMOUSE rdcu_win386_mouse;
extern int rdcu_mouse_input_open;
void __cdecl rdcu_mouse_pm_api(int system_vm, u32 *client);
#endif

#endif
