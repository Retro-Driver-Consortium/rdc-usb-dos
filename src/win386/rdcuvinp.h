/* Enhanced-mode live input host: HID reports to VKD, the System VM callback
   and the DOS mailbox (design record 0010, sections 7, 8.2, 19.4, 20.8 and 22.10). */
#ifndef RDCUVINP_H
#define RDCUVINP_H

#include "rdcuvkbd.h"
#include "rdcuvmou.h"

/* Class ticks between lock-light reads (record 0010, section 22.10). */
#define RDCU_VINPUT_LED_TICKS 10

/* Posted mouse events kept by ID. VMM passes only the reference dword. */
#define RDCU_VINPUT_POSTS 4

/* The VMM, VKD and VMD services the host calls. The image binds them to the
   service wrappers; a host model supplies fakes. */
typedef struct {
    u32 (*sys_vm)(void);
    u32 (*kbd_owner)(void);
    u32 (*mouse_owner)(void);
    u32 (*vm_status)(u32 vm);
    const u8 *(*vm_memory)(u32 vm);
    unsigned (*force)(u32 focus, const u8 *bytes, unsigned count);
    u32 (*global_event)(void);
    void (*cancel_global)(u32 handle);
    u32 (*priority_event)(u32 vm, u32 reference);
    void (*cancel_priority)(u32 handle);
    void (*set_leds)(u32 indicators);
    void (*log)(const char *line);
    /* The validated offer's published phase is Running (rdcuvxd.c), and
       the step that opens the PM entry and binds the mailbox. */
    int (*offer_running)(void);
    void (*run_offer)(RDCU_MOUSE_OFFER *offer);
    const RDCU_VMOUSE_EXEC *exec;
} RDCU_VINPUT_OPS;

typedef struct {
    const RDCU_VINPUT_OPS *ops;
    RDCU_VMOUSE *mouse;
    RDCU_MOUSE_OFFER *offer;
    const int *offer_open;
    int admitted;
    RDCU_VKBD keys;
    u8 key_bytes[64];
    u32 buttons;
    u32 event_handle;
    int event_owed;
    int last_leds;
    u32 leds_wanted;
    int leds_owed, led_read_owed;
    u32 led_countdown, led_ticks;
    RDCU_MOUSE_POST posts[RDCU_VINPUT_POSTS];
    u32 post_handles[RDCU_VINPUT_POSTS];
} RDCU_VINPUT;

/* Client_Reg_Struc, Windows 3.0 and 3.1 VMM.INC: 27 dwords. */
#define RDCU_CLIENT_DWORDS 27

/* The callback registers of rdcu_mouse_callback_regs into the client frame's
   low words, the high words kept. */
void rdcu_vinput_client_regs(u32 *client, const RDCU_MOUSE_REPORT *report, u8 previous);
/* CB_VM_Status and CB_High_Linear of a VM control block (VMM.INC). */
u32 rdcu_vinput_cb_status(const volatile u32 *control_block);
const u8 *rdcu_vinput_cb_memory(const volatile u32 *control_block);

/* Device_Init or a model's setup. Leaves delivery closed. */
void rdcu_vinput_init(RDCU_VINPUT *input, const RDCU_VINPUT_OPS *ops,
                      RDCU_VMOUSE *mouse, RDCU_MOUSE_OFFER *offer, const int *offer_open);
/* Opens delivery. The caller has seen a running offer. */
void rdcu_vinput_admit(RDCU_VINPUT *input);
int rdcu_vinput_live(const RDCU_VINPUT *input);
/* The deferred class tick, before admission: a Prepared offer whose
   published phase is Running moves to Running and opens the PM entry. */
void rdcu_vinput_advance(RDCU_VINPUT *input);
/* Sys_VM_Terminate and System_Exit: closes delivery, cancels the posted
   events and drops queued input. The caller retires the callback. */
void rdcu_vinput_close(RDCU_VINPUT *input);

/* Pump context (deferred or work), never at hardware interrupt time. */
void rdcu_vinput_key(RDCU_VINPUT *input, unsigned source, u8 usage,
                     const u8 *bytes, unsigned count);
void rdcu_vinput_pointer(RDCU_VINPUT *input, u32 button_flags, int wheel, int pan,
                         int absolute, long x, long y);
/* The deferred class tick. Applies a lock-light change and asks for the
   input event while keys, a PM retry or a light read are owed. */
void rdcu_vinput_tick(RDCU_VINPUT *input);

/* The input global event: VKD delivery, the lock-light read and the PM
   eligibility signal of a refused System VM entry. */
void rdcu_vinput_event(RDCU_VINPUT *input);
/* The System VM priority event with its reference and client frame. */
void rdcu_vinput_mouse_event(RDCU_VINPUT *input, u32 reference, void *client);

#ifdef RDCU_POLL_CLASSES
extern RDCU_VINPUT rdcu_win386_input;
void rdcu_vinput_start(void);
void rdcu_vinput_class_tick(void);
void rdcu_vinput_stop(void);
#endif

#endif
