/* System VM callback lifetime and nested execution (0010 section 20.8). */
#include "rdcuvmou.h"

/* VMStat_PM_Exec, Windows 3.0 and 3.1 VMM.INC. */
#define VM_PM_EXEC 0x20

void rdcu_vmouse_register(RDCU_VMOUSE *mouse, u16 selector, u16 offset)
{
    mouse->source.head = mouse->source.count = 0;
    mouse->source.delivered = 0;
    mouse->source.queue_buttons = 0;
    mouse->release_pending = 0;
    ++mouse->generation;
    mouse->pending = mouse->waiting_for_pm = 0;
    mouse->selector = selector;
    mouse->offset = offset;
}

int rdcu_vmouse_current(const RDCU_VMOUSE *mouse, u32 generation)
{
    return mouse->selector && mouse->generation == generation;
}

/* The callback carries signed motion words including wheel and pan. */
static int mouse_sum(int a, int b, int min, int max)
{
    if (b > max - a)
        return max;
    if (b < min - a)
        return min;
    return a + b;
}

void rdcu_mouse_report(RDCU_MOUSE_PRODUCER *source, const RDCU_MOUSE_REPORT *report,
                       void (*log)(const char *))
{
    int buttons = report->buttons & 0x1F;
    RDCU_MOUSE_ENTRY *entry = 0;
    RDCU_MOUSE_REPORT *delta;
    int overflow = 0, previous = source->queue_buttons;

    if (source->count) {
        entry = &source->entries[(source->head + source->count - 1) % RDCU_MOUSE_QUEUE_SIZE];
        previous = entry->delta.buttons;
    } else if (buttons == source->queue_buttons && !report->absolute &&
             !report->x && !report->y && !report->wheel && !report->pan)
        return;

    if (!entry || entry->delta.buttons != buttons) {
        /* The head can carry motion after its button state was delivered. */
        if (source->count == RDCU_MOUSE_QUEUE_SIZE ||
            (source->count == RDCU_MOUSE_TRANSITIONS &&
             source->entries[source->head].delta.buttons != source->queue_buttons)) {
            source->head = source->count = 0;
            overflow = 1;
            previous = source->queue_buttons;
        }
        entry = &source->entries[(source->head + source->count) % RDCU_MOUSE_QUEUE_SIZE];
        ++source->count;
        entry->delta.x = entry->delta.y = entry->delta.wheel = entry->delta.pan = 0;
        entry->delta.buttons = buttons;
        entry->delta.absolute = 0;
        entry->absolute = 0;
        if (buttons != previous) {
            entry->edge = *report;
            if (!report->absolute) {
                entry->edge.x = mouse_sum(0, report->x, -32768, 32767);
                entry->edge.y = mouse_sum(0, report->y, -32768, 32767);
            }
            entry->edge.wheel = mouse_sum(0, report->wheel, -32768, 32767);
            entry->edge.pan = mouse_sum(0, report->pan, -32768, 32767);
        }
    }

    if (buttons == previous) {
        delta = &entry->delta;
        if (report->absolute) {
            entry->absolute_x = (u16)report->x;
            entry->absolute_y = (u16)report->y;
            entry->absolute = 1;
        } else {
            delta->x = mouse_sum(delta->x, report->x, -32768, 32767);
            delta->y = mouse_sum(delta->y, report->y, -32768, 32767);
        }
        delta->wheel = mouse_sum(delta->wheel, report->wheel, -32768, 32767);
        delta->pan = mouse_sum(delta->pan, report->pan, -32768, 32767);
    }

    if (overflow) {
        ++source->resynchronizations;
        log("System VM mouse state resynchronized"); /* DRAFT */
    }
}

static void mouse_peek(const RDCU_MOUSE_PRODUCER *source, RDCU_MOUSE_REPORT *report)
{
    const RDCU_MOUSE_ENTRY *entry;

    entry = &source->entries[source->head];
    *report = entry->delta;
    if (report->buttons != source->queue_buttons) {
        *report = entry->edge;
        report->buttons = entry->delta.buttons;
    } else if (entry->absolute && !report->x && !report->y) {
        report->absolute = 1;
        report->x = entry->absolute_x;
        report->y = entry->absolute_y;
    }
}

static void mouse_take(RDCU_MOUSE_PRODUCER *source, const RDCU_MOUSE_REPORT *report)
{
    RDCU_MOUSE_ENTRY *entry = &source->entries[source->head];

    if (source->queue_buttons != report->buttons) {
        source->queue_buttons = (u8)report->buttons;
        if (entry->absolute || entry->delta.x || entry->delta.y ||
            entry->delta.wheel || entry->delta.pan)
            return;
    } else if (entry->absolute && !report->absolute) {
        entry->delta.x = entry->delta.y = entry->delta.wheel = entry->delta.pan = 0;
        return;
    }
    source->head = (source->head + 1) % RDCU_MOUSE_QUEUE_SIZE;
    --source->count;
}

int rdcu_vmouse_deliver(RDCU_VMOUSE *mouse, u32 generation,
                        const RDCU_VMOUSE_EXEC *exec, void *client)
{
    static const RDCU_MOUSE_REPORT release = {0};
    RDCU_MOUSE_REPORT report;
    int from_v86, in_pm, delivered = 0;

    if (mouse->active || !rdcu_vmouse_current(mouse, generation))
        return 0;
    if (!mouse->release_pending && !mouse->source.count)
        return 0;
    mouse->active = 1;
    exec->save(client);
    from_v86 = !(exec->status(client) & VM_PM_EXEC);
    if (from_v86)
        exec->set_pm(client);
    in_pm = (exec->status(client) & VM_PM_EXEC) != 0;
    if (in_pm && rdcu_vmouse_current(mouse, generation)) {
        exec->begin(client);
        if (rdcu_vmouse_current(mouse, generation) &&
            (mouse->release_pending || mouse->source.count)) {
            if (mouse->release_pending) {
                report = release;
                mouse->release_pending = 0;
            } else {
                mouse_peek(&mouse->source, &report);
                /* Stage incoming reports behind this callback before VMM can
                   dispatch events. The stack copy survives queue overflow. */
                mouse_take(&mouse->source, &report);
            }
            exec->call(client, mouse->selector, mouse->offset, &report,
                       mouse->source.delivered);
            delivered = 1;
        }
        exec->end(client);
    }
    if (from_v86 && in_pm)
        exec->set_v86(client);
    exec->restore(client);
    if (delivered && rdcu_vmouse_current(mouse, generation))
        mouse->source.delivered = (u8)report.buttons;
    mouse->active = 0;
    return delivered;
}

void rdcu_mouse_clear(volatile RDCU_MOUSE_BLOCK *block)
{
    if (!block)
        return;
    block->dx = block->dy = 0;
    block->wheel = 0;
    block->buttons = 0;
    block->events = 0;
    block->x = block->y = 0;
}

void rdcu_mouse_bind(RDCU_MOUSE_MAILBOX *mailbox, volatile RDCU_MOUSE_BLOCK *block,
                     u32 generation)
{
    rdcu_mouse_clear(block);
    mailbox->block = block;
    mailbox->generation = generation;
}

void rdcu_mouse_revoke(RDCU_MOUSE_MAILBOX *mailbox)
{
    rdcu_mouse_clear(mailbox->block);
    mailbox->block = 0;
    mailbox->generation = 0;
}

int rdcu_mouse_mail(RDCU_MOUSE_MAILBOX *mailbox, u32 generation, int dos_owner,
                    const RDCU_MOUSE_REPORT *report)
{
    volatile RDCU_MOUSE_BLOCK *block = mailbox->block;
    u8 presses, buttons = (u8)(report->buttons & 0x1F);

    if (!dos_owner || !generation || mailbox->generation != generation || !block)
        return 0;
    if (report->absolute) {
        block->x = (u16)report->x;
        block->y = (u16)report->y;
        block->events |= 1;
    } else {
        block->dx = (s16)mouse_sum(block->dx, report->x, -32000, 32000);
        block->dy = (s16)mouse_sum(block->dy, report->y, -32000, 32000);
    }
    block->wheel = (s8)mouse_sum(block->wheel, report->wheel, -127, 127);
    presses = buttons & (u8)~block->buttons;
    block->events |= (u8)(((presses & 7) << 4) | ((presses & 0x18) >> 2));
    block->buttons = buttons;
    ++block->sequence;
    return 1;
}

int rdcu_mouse_pm_register(RDCU_VMOUSE *mouse, int system_vm, u16 ax, u16 cx, u16 dx)
{
    if (!system_vm)
        return 0;
    if (ax == 2) {
        rdcu_vmouse_register(mouse, 0, 0);
        return 1;
    }
    if (ax != 1 || !cx)
        return 0;
    rdcu_vmouse_register(mouse, cx, dx);
    return 1;
}

void rdcu_mouse_callback_regs(const RDCU_MOUSE_REPORT *report, u8 previous,
                              RDCU_MOUSE_REGS *regs)
{
    regs->ax = (u16)report->x;
    regs->bx = (u16)report->y;
    regs->cx = (u16)((report->buttons & 0x1F) | ((previous & 0x1F) << 8));
    regs->dx = (u16)report->wheel;
    regs->si = (u16)report->pan;
    regs->di = report->absolute ? 1 : 0;
}

static void set_mouse_offer_phase(RDCU_MOUSE_OFFER *offer, unsigned phase)
{
    offer->phase = phase;
    if (phase == OFFER_RUNNING)
        rdcu_mouse_bind(&offer->route, offer->resident, offer->generation);
}

int rdcu_mouse_offer_prepare(RDCU_MOUSE_OFFER *offer, u16 segment, u16 offset,
                             unsigned size, u32 offer_linear, u32 offer_size,
                             u32 dos_base, u32 generation, u32 low, u32 high)
{
    const unsigned mouse_size = sizeof(RDCU_MOUSE_BLOCK);
    u32 linear = ((u32)segment << 4) + offset;
    u32 end = linear + mouse_size;

    if (size != mouse_size ||
        (u32)offset + mouse_size > 0x10000UL ||
        linear < low || end > high ||
        (linear < offer_linear + offer_size && end > offer_linear) ||
        dos_base > ~(u32)0 - (end - 1))
        return 0;
    offer->resident = (volatile RDCU_MOUSE_BLOCK *)(dos_base + linear);
    offer->generation = generation;
    set_mouse_offer_phase(offer, OFFER_PREPARED);
    return 1;
}

void rdcu_mouse_offer_run(RDCU_MOUSE_OFFER *offer)
{
    if (offer->phase == OFFER_PREPARED) {
        set_mouse_offer_phase(offer, OFFER_RUNNING);
#ifdef RDCU_WIN386_INPUT
        rdcu_mouse_input_open = 1;
#endif
    }
}

void rdcu_mouse_offer_revoke(RDCU_MOUSE_OFFER *offer)
{
    rdcu_mouse_revoke(&offer->route);
    offer->resident = 0;
    offer->generation = 0;
    set_mouse_offer_phase(offer, OFFER_PENDING);
}

void rdcu_mouse_teardown(RDCU_VMOUSE *mouse)
{
    rdcu_vmouse_register(mouse, 0, 0);
}

void rdcu_mouse_interrupt(int *poll_pending)
{
    *poll_pending = 1;
}

static int mouse_delivery_owed(const RDCU_VMOUSE *mouse)
{
    return mouse->release_pending ||
           (mouse->owner == RDCU_MOUSE_WINDOWS && mouse->source.count);
}

static void post_callback(RDCU_VMOUSE *mouse, RDCU_MOUSE_POST_FN post)
{
    if (!mouse->pending && !mouse->waiting_for_pm) {
        /* Zero is reserved for an uninitialized event number. */
        if (++mouse->event_number == 0)
            ++mouse->event_number;
        mouse->post.id = mouse->event_number;
        mouse->post.generation = mouse->generation;
        mouse->post.ownership = mouse->ownership;
        mouse->pending = 1;
        post(mouse->post);
    }
}

void rdcu_mouse_owner(RDCU_VMOUSE *mouse, RDCU_MOUSE_MAILBOX *mailbox,
                      int owner, RDCU_MOUSE_POST_FN post)
{
    RDCU_MOUSE_PRODUCER *source = &mouse->source;

    if (owner == mouse->owner)
        return;
    ++mouse->ownership;
    mouse->pending = 0;
    if (mouse->owner == RDCU_MOUSE_WINDOWS) {
        source->head = source->count = 0;
        source->queue_buttons = 0;
        /* An active callback commits its delivered buttons on unwind. */
        if (rdcu_vmouse_current(mouse, mouse->generation))
            mouse->release_pending = mouse->active || source->delivered;
    } else if (mouse->owner == RDCU_MOUSE_DOS) {
        rdcu_mouse_clear(mailbox->block);
    }
    mouse->owner = owner;
    if (mouse->release_pending)
        post_callback(mouse, post);
}

void rdcu_mouse_input(RDCU_VMOUSE *mouse, RDCU_MOUSE_MAILBOX *mailbox, u32 generation,
                      const RDCU_MOUSE_REPORT *report, void (*log)(const char *),
                      RDCU_MOUSE_POST_FN post)
{
    if (mouse->owner == RDCU_MOUSE_WINDOWS) {
        if (!rdcu_vmouse_current(mouse, mouse->generation))
            return;
        rdcu_mouse_report(&mouse->source, report, log);
        if (!mouse->dispatching || mouse->post.generation != mouse->generation)
            post_callback(mouse, post);
        return;
    }
    rdcu_mouse_mail(mailbox, generation, mouse->owner == RDCU_MOUSE_DOS, report);
}

void rdcu_mouse_dispatch(RDCU_VMOUSE *mouse, RDCU_MOUSE_POST event,
                         const RDCU_VMOUSE_EXEC *exec, void *client, RDCU_MOUSE_POST_FN post)
{
    unsigned delivered = 0;

    if (!mouse->pending || !event.id || event.id != mouse->post.id ||
        event.ownership != mouse->ownership ||
        !rdcu_vmouse_current(mouse, event.generation))
        return;
    mouse->pending = 0;
    if (mouse->active)
        return;               /* The active dispatch rechecks work on unwind. */

    mouse->dispatching = 1;
    while (event.ownership == mouse->ownership && event.generation == mouse->generation &&
           delivered < RDCU_MOUSE_EVENT_DELIVERIES) {
        if (!mouse->source.delivered)
            mouse->release_pending = 0;
        if (!mouse_delivery_owed(mouse))
            break;
        if (!rdcu_vmouse_deliver(mouse, event.generation, exec, client)) {
            if (event.ownership == mouse->ownership &&
                rdcu_vmouse_current(mouse, event.generation))
                mouse->waiting_for_pm = 1;
            break;
        }
        ++delivered;
    }
    mouse->dispatching = 0;

    if (rdcu_vmouse_current(mouse, mouse->generation) && mouse_delivery_owed(mouse))
        post_callback(mouse, post);
}

void rdcu_mouse_pm_eligible(RDCU_VMOUSE *mouse, RDCU_MOUSE_POST_FN post)
{
    if (!mouse->waiting_for_pm)
        return;
    mouse->waiting_for_pm = 0;
    if (mouse_delivery_owed(mouse) && rdcu_vmouse_current(mouse, mouse->generation))
        post_callback(mouse, post);
}

int rdcu_mouse_discover(u16 ax, u16 bx, u16 device_id, u16 selector, u16 offset,
                        u16 *es, u16 *di)
{
    if (ax != 0x1684 || bx != device_id || !selector)
        return 0;
    *es = selector;
    *di = offset;
    return 1;
}

#ifdef RDCU_WIN386_INPUT
RDCU_VMOUSE rdcu_win386_mouse;
int rdcu_mouse_input_open;

void __cdecl rdcu_mouse_pm_api(int system_vm, u32 *client)
{
    /* Client_Reg_Struc (VMM.INC), dword indices for EDX, ECX and EAX. */
    enum { CLIENT_EDX = 5, CLIENT_ECX = 6, CLIENT_EAX = 7 };

    u16 function = (u16)client[CLIENT_EAX];
    u16 status = 1;

    if ((function != 1 || rdcu_mouse_input_open) &&
        rdcu_mouse_pm_register(&rdcu_win386_mouse, system_vm, function,
                               (u16)client[CLIENT_ECX], (u16)client[CLIENT_EDX]))
        status = 0;
    client[CLIENT_EAX] = (client[CLIENT_EAX] & 0xFFFF0000UL) | status;
}
#endif
