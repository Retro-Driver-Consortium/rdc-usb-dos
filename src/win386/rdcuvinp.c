/* Enhanced-mode live input host (design record 0010, sections 7, 8.2, 19.4,
   20.8 and 22.10). The HID glue's reports arrive in the pump's global event.
   VKD delivery and the lock-light read run in a separate input global event,
   and the Windows mouse callback in a System VM priority event. VMM dispatches
   these events one at a time; only Resume_Exec inside the callback lets the
   pump or the input event run, which the callback's queue rules allow. */
#include "rdcuvinp.h"
#include "rdcuhdsg.h"
#include "rdcuspd.h"

static RDCU_VINPUT *bound;

/* Client_Reg_Struc dword indices (VMM.INC). */
enum { CLIENT_EDI = 0, CLIENT_ESI = 1, CLIENT_EBX = 4, CLIENT_EDX = 5,
       CLIENT_ECX = 6, CLIENT_EAX = 7 };
/* VM control block dword indices: CB_VM_Status 00h, CB_High_Linear 04h. */
enum { CB_VM_STATUS = 0, CB_HIGH_LINEAR = 1 };

static u32 low_word(u32 dword, u16 value)
{
    return (dword & 0xFFFF0000UL) | value;
}

void rdcu_vinput_client_regs(u32 *client, const RDCU_MOUSE_REPORT *report, u8 previous)
{
    RDCU_MOUSE_REGS regs;

    rdcu_mouse_callback_regs(report, previous, &regs);
    client[CLIENT_EAX] = low_word(client[CLIENT_EAX], regs.ax);
    client[CLIENT_EBX] = low_word(client[CLIENT_EBX], regs.bx);
    client[CLIENT_ECX] = low_word(client[CLIENT_ECX], regs.cx);
    client[CLIENT_EDX] = low_word(client[CLIENT_EDX], regs.dx);
    client[CLIENT_ESI] = low_word(client[CLIENT_ESI], regs.si);
    client[CLIENT_EDI] = low_word(client[CLIENT_EDI], regs.di);
}

u32 rdcu_vinput_cb_status(const volatile u32 *control_block)
{
    return control_block[CB_VM_STATUS];
}

const u8 *rdcu_vinput_cb_memory(const volatile u32 *control_block)
{
    return (const u8 *)control_block[CB_HIGH_LINEAR];
}

static void clear_keys(RDCU_VKBD *keys)
{
    unsigned i, j;

    keys->queued = keys->reserved = keys->repeat = 0;
    for (i = 0; i < RDCU_KEY_SOURCES; ++i)
        for (j = 0; j < sizeof(keys->down[i]); ++j)
            keys->down[i][j] = 0;
    for (i = 0; i < sizeof(keys->held); ++i)
        keys->held[i] = 0;
}

void rdcu_vinput_init(RDCU_VINPUT *input, const RDCU_VINPUT_OPS *ops,
                      RDCU_VMOUSE *mouse, RDCU_MOUSE_OFFER *offer, const int *offer_open)
{
    unsigned i;

    input->ops = ops;
    input->mouse = mouse;
    input->offer = offer;
    input->offer_open = offer_open;
    input->admitted = 0;
    input->keys.bytes = input->key_bytes;
    input->keys.capacity = sizeof(input->key_bytes);
    clear_keys(&input->keys);
    input->buttons = 0;
    input->event_handle = 0;
    input->event_owed = 0;
    input->last_leds = -1;
    input->leds_wanted = 0;
    input->leds_owed = input->led_read_owed = 0;
    input->led_countdown = input->led_ticks = 0;
    for (i = 0; i < RDCU_VINPUT_POSTS; ++i) {
        input->posts[i].id = 0;
        input->post_handles[i] = 0;
    }
    bound = input;
}

void rdcu_vinput_admit(RDCU_VINPUT *input)
{
    input->led_ticks = input->led_countdown = RDCU_VINPUT_LED_TICKS;
    input->admitted = 1;
}

int rdcu_vinput_live(const RDCU_VINPUT *input)
{
    return input->admitted && input->offer_open && *input->offer_open &&
           input->offer && input->offer->phase == OFFER_RUNNING;
}

void rdcu_vinput_advance(RDCU_VINPUT *input)
{
    if (input->offer && input->offer->phase == OFFER_PREPARED &&
        input->ops->offer_running())
        input->ops->run_offer(input->offer);
}

static void request_event(RDCU_VINPUT *input)
{
    input->event_owed = 1;
    if (!input->event_handle)
        input->event_handle = input->ops->global_event();
}

void rdcu_vinput_close(RDCU_VINPUT *input)
{
    unsigned i;

    input->admitted = 0;
    if (input->event_handle)
        input->ops->cancel_global(input->event_handle);
    input->event_handle = 0;
    input->event_owed = 0;
    for (i = 0; i < RDCU_VINPUT_POSTS; ++i) {
        /* A handle is cleared at callback entry, so only unentered events
           are cancelled (Cancel_Priority_VM_Event, VDAG31.TXT). */
        if (input->post_handles[i])
            input->ops->cancel_priority(input->post_handles[i]);
        input->post_handles[i] = 0;
        input->posts[i].id = 0;
    }
    clear_keys(&input->keys);
    input->buttons = 0;
    input->leds_owed = input->led_read_owed = 0;
    input->last_leds = -1;
}

/* rdc-usb-function-drivers' NT indicator bits from the lock byte of
   rdcu_vkbd_leds, as the DOS host's rdcuhid.c maps them. */
static u32 indicators(int leds)
{
    return ((leds & 4) ? ULED_SCROLL : 0) | ((leds & 1) ? ULED_NUM : 0) |
           ((leds & 2) ? ULED_CAPS : 0);
}

void rdcu_vinput_key(RDCU_VINPUT *input, unsigned source, u8 usage,
                     const u8 *bytes, unsigned count)
{
    if (!rdcu_vinput_live(input))
        return;
    rdcu_vkbd_queue(&input->keys, source, usage, bytes, count);
    if (input->keys.queued)
        request_event(input);
}

static void post_mouse(RDCU_MOUSE_POST post)
{
    RDCU_VINPUT *input = bound;
    unsigned slot = (unsigned)(post.id % RDCU_VINPUT_POSTS);
    u32 handle;

    /* An older event in this slot carries a stale ID and could only be
       rejected at dispatch. */
    if (input->post_handles[slot])
        input->ops->cancel_priority(input->post_handles[slot]);
    input->post_handles[slot] = 0;
    input->posts[slot] = post;
    handle = input->ops->priority_event(input->ops->sys_vm(), post.id);
    input->post_handles[slot] = handle;
    if (!handle) {
        /* Not scheduled: retry on the next eligibility signal, as after a
           refused PM entry. */
        input->posts[slot].id = 0;
        input->mouse->pending = 0;
        input->mouse->waiting_for_pm = 1;
    }
}

static int mouse_owner(const RDCU_VINPUT *input)
{
    u32 owner = input->ops->mouse_owner();

    if (!owner)
        return RDCU_MOUSE_NO_OWNER;
    return owner == input->ops->sys_vm() ? RDCU_MOUSE_WINDOWS : RDCU_MOUSE_DOS;
}

/* A relative motion held where /SPEED:n's 32-bit product, at 400 percent and
   with its remainder, cannot overflow and turn the pointer round. */
static int reach(int v)
{
    return v > 5000000 ? 5000000 : v < -5000000 ? -5000000 : v;
}

void rdcu_vinput_pointer(RDCU_VINPUT *input, u32 button_flags, int wheel, int pan,
                         int absolute, long x, long y)
{
    static const u32 down[5] = {
        UMOU_LEFT_DOWN, UMOU_RIGHT_DOWN, UMOU_MIDDLE_DOWN, UMOU_B4_DOWN, UMOU_B5_DOWN
    };
    static const u32 up[5] = {
        UMOU_LEFT_UP, UMOU_RIGHT_UP, UMOU_MIDDLE_UP, UMOU_B4_UP, UMOU_B5_UP
    };
    RDCU_MOUSE_REPORT report;
    RDCU_MOUSE_OFFER *offer = input->offer;
    unsigned i;

    if (!rdcu_vinput_live(input))
        return;
    for (i = 0; i < 5; ++i) {
        if (button_flags & down[i])
            input->buttons |= 1UL << i;
        if (button_flags & up[i])
            input->buttons &= ~(1UL << i);
    }
    report.x = (int)x;
    report.y = (int)y;
    report.wheel = (button_flags & UMOU_WHEEL) ? wheel : 0;
    report.pan = pan;
    report.buttons = (int)input->buttons;
    report.absolute = absolute != 0;
    if (!report.absolute) {
        report.x = reach(report.x);
        report.y = reach(report.y);
        mouse_speed(&report.x, &report.y);      /* /SPEED:n, as in DOS */
    }
    rdcu_mouse_owner(input->mouse, &offer->route, mouse_owner(input), post_mouse);
    rdcu_mouse_input(input->mouse, &offer->route, offer->generation, &report,
                     input->ops->log, post_mouse);
}

void rdcu_vinput_tick(RDCU_VINPUT *input)
{
    if (!rdcu_vinput_live(input))
        return;
    if (input->leds_owed) {
        /* HID class calls stay in the pump (rdcuhdsg.h). */
        input->leds_owed = 0;
        input->ops->set_leds(input->leds_wanted);
    }
    if (input->led_ticks && !--input->led_countdown) {
        input->led_countdown = input->led_ticks;
        input->led_read_owed = 1;
    }
    if (input->keys.queued || input->led_read_owed || input->mouse->waiting_for_pm ||
        (input->event_owed && !input->event_handle))
        request_event(input);
}

void rdcu_vinput_event(RDCU_VINPUT *input)
{
    const RDCU_VINPUT_OPS *ops = input->ops;
    u32 focus, status;
    const u8 *memory;

    input->event_handle = 0;
    input->event_owed = 0;
    if (!rdcu_vinput_live(input))
        return;
    focus = ops->kbd_owner();
    status = focus ? ops->vm_status(focus) : 0;
    rdcu_vkbd_event(&input->keys, 1, focus, status, ops->force);
    if (input->led_read_owed) {
        input->led_read_owed = 0;
        memory = rdcu_vkbd_ready(1, focus, status) ? ops->vm_memory(focus) : 0;
        if (memory && rdcu_vkbd_sync_leds(1, focus, status, memory, &input->last_leds)) {
            input->leds_wanted = indicators(input->last_leds);
            input->leds_owed = 1;
        }
    }
    rdcu_mouse_pm_eligible(input->mouse, post_mouse);
}

void rdcu_vinput_mouse_event(RDCU_VINPUT *input, u32 reference, void *client)
{
    unsigned slot = (unsigned)(reference % RDCU_VINPUT_POSTS);
    RDCU_MOUSE_POST event = input->posts[slot];

    if (!reference || event.id != reference)
        return;
    /* Entered: this handle must not be cancelled any more. */
    input->post_handles[slot] = 0;
    rdcu_mouse_dispatch(input->mouse, event, input->ops->exec, client, post_mouse);
}

/* The HID glue's and the key translator's host entries (rdcuhdsg.h, rdcukey.h). */
void plat_key(unsigned source, u8 usage, const u8 *sc, int n)
{
    if (bound && n > 0)
        rdcu_vinput_key(bound, source, usage, sc, (unsigned)n);
}

void OsMouseInput(const USB_MOUSE_EVENT *event)
{
    if (bound)
        rdcu_vinput_pointer(bound, event->ButtonFlags, event->Wheel, event->Pan,
                            event->Absolute, (long)event->X, (long)event->Y);
}
