/* Host contract fixture for design record 0010, sections 7, 8, 19.4 and 19.8. */
#ifndef RDCU_TEST_ENH_INPUT
#error RDCU_TEST_ENH_INPUT is required for this host model
#endif

#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcukey.h"
#include "rdcuhdsg.h"
#include "rdcuvkbd.h"
#include "rdcuvmou.h"
#include "mouse-layout.h"

#define VM_CREATING 0x04
#define VM_NOT_EXECUTABLE 0x10
#define SHIFT_BYTE 0x417

struct vm {
    unsigned status;
    u8 low_memory[SHIFT_BYTE + 1];
};

static struct vm system_vm, dos_vm, *focus;
static int ready, in_global_event;
static int force_calls, outside_event, force_room;
static struct vm *forced_vm;
static u8 accepted[64];
static unsigned accepted_count;

static unsigned checks, failures;
static const char *selected_case;

static void check(int pass, const char *name)
{
    if (selected_case && strcmp(selected_case, name) != 0)
        return;
    ++checks;
    if (!pass) {
        ++failures;
        fprintf(stderr, "FAIL %s\n", name);
    }
    if (selected_case) {
        printf("enhkbmodel: %u checks, %u failures\n", checks, failures);
        exit(failures != 0);
    }
}

/* Fake VKD. The fixture chooses how many bytes VKD accepts, including bytes
   that VKD could consume as a hot key. A call it cannot take whole answers with the count it
   was given, as the service that restores ECX does. */
static unsigned vkd_force_keys(u32 target, const u8 *bytes, unsigned count)
{
    unsigned taken = count;
    ++force_calls;
    outside_event += !in_global_event;
    forced_vm = (struct vm *)target;
    if (taken > (unsigned)force_room)
        taken = (unsigned)force_room;
    if (taken <= sizeof(accepted) - accepted_count) {
        memcpy(accepted + accepted_count, bytes, taken);
        accepted_count += taken;
    }
    force_room -= (int)taken;
    return taken < count ? count : 0;
}

static u8 key_queue[16];
static RDCU_VKBD keys = {key_queue, sizeof(key_queue), 0, 0, 0, {{0}}, {0}};
static int last_leds, led_updates;

static unsigned focus_status(void)
{
    return focus ? focus->status : 0;
}

static void drain_keys(void)
{
    rdcu_vkbd_event(&keys, ready, (u32)focus, focus_status(), vkd_force_keys);
}

void plat_key(unsigned source, u8 usage, const u8 *bytes, int count)
{
    rdcu_vkbd_queue(&keys, source, usage, bytes, (unsigned)count);
}

static void sync_leds(void)
{
    if (rdcu_vkbd_sync_leds(ready, (u32)focus, focus_status(),
                           focus ? focus->low_memory : NULL, &last_leds))
        ++led_updates;
}

static void global_event(void)
{
    in_global_event = 1;
    drain_keys();
    sync_leds();
    in_global_event = 0;
}

#define MB_ABSOLUTE 0x01
#define MB_PRESSES  0x70

static RDCU_MOUSE_BLOCK mailbox;
static RDCU_MOUSE_MAILBOX dos_route;
static u32 offer_generation;

/* An offer, with non-mouse fields and the resident extent valid. */
#define OFFER_SIZE RDHO_SIZE
#define OFFER_LINEAR 0x10200UL
#define MOUSE_SIZE 16U

static void prepare_mouse_offer(unsigned segment, unsigned offset,
                                unsigned size, RDCU_MOUSE_OFFER *offer)
{
    rdcu_mouse_offer_prepare(offer, (u16)segment, (u16)offset, size,
                             OFFER_LINEAR, OFFER_SIZE, 0, 9, RDHO_LOW, RDHO_HIGH);
}

static RDCU_VMOUSE mouse_callback;
static RDCU_MOUSE_POST scheduled;
static int callback_schedules;
#define callback_pending mouse_callback.pending
#define callback_waiting_for_pm mouse_callback.waiting_for_pm
#define posted_event scheduled.id
#define posted_generation scheduled.generation
#define MOUSE_EVENT_DELIVERIES RDCU_MOUSE_EVENT_DELIVERIES
static unsigned pointer_reports;
static unsigned resync_lines;
static int resync_text_ok;

static void pointer_log(const char *line)
{
    ++resync_lines;
    resync_text_ok = strcmp(line, "System VM mouse state resynchronized") == 0;
}

static RDCU_MOUSE_REPORT delivered_pointer[2 * RDCU_MOUSE_QUEUE_SIZE];
static unsigned callback_calls;
static u16 delivered_buttons[2 * RDCU_MOUSE_QUEUE_SIZE];

static void schedule_callback(RDCU_MOUSE_POST post)
{
    scheduled = post;
    ++callback_schedules;
}

static void pointer_input(const RDCU_MOUSE_REPORT *event)
{
    ++pointer_reports;
    rdcu_mouse_input(&mouse_callback, &dos_route, offer_generation, event,
                     pointer_log, schedule_callback);
}

static int mouse_pm_entry(const struct vm *caller, u16 ax, u16 cx, u16 dx)
{
    return rdcu_mouse_pm_register(&mouse_callback, caller == &system_vm, ax, cx, dx);
}

static void reset_pointer_fixture(void)
{
    memset(&mouse_callback, 0, sizeof(mouse_callback));
    memset(&mailbox, 0, sizeof(mailbox));
    memset(delivered_pointer, 0, sizeof(delivered_pointer));
    memset(delivered_buttons, 0, sizeof(delivered_buttons));
    memset(&scheduled, 0, sizeof(scheduled));
    callback_calls = pointer_reports = callback_schedules = 0;
    resync_lines = resync_text_ok = 0;
    offer_generation = 1;
    rdcu_mouse_bind(&dos_route, &mailbox, offer_generation);
}

/* A mailbox read takes the latched presses without consuming the position. */
static unsigned take_mailbox_presses(void)
{
    unsigned presses = (mailbox.events & MB_PRESSES) >> 4;
    mailbox.events &= (u8)~MB_PRESSES;
    return presses;
}

struct pointer_axis {
    int position, low, high, motion;
};

static void pull_relative(struct pointer_axis *axis, int delta)
{
    axis->motion = (s16)((u16)axis->motion + (u16)delta);
    axis->position = (s16)((u16)axis->position + (u16)delta);
    if (axis->position < axis->low)
        axis->position = axis->low;
    if (axis->position > axis->high)
        axis->position = axis->high;
}

static void pull_absolute(struct pointer_axis *axis, u16 position)
{
    int scaled;

    if (axis->high < axis->low)
        return;
    /* Match INT 33h's rounded high word of the unsigned product. */
    scaled = axis->low +
             (int)(((unsigned long)(axis->high - axis->low) * position + 0x8000UL) >> 16);
    axis->motion = (s16)((u16)axis->motion + (u16)(scaled - axis->position));
    axis->position = scaled;
}

static unsigned pull_pointer(struct pointer_axis *x, struct pointer_axis *y, int *wheel)
{
    pull_relative(x, mailbox.dx);
    pull_relative(y, mailbox.dy);
    mailbox.dx = mailbox.dy = 0;
    *wheel = (s8)((u8)*wheel + (u8)mailbox.wheel);
    mailbox.wheel = 0;
    if (mailbox.events & MB_ABSOLUTE) {
        mailbox.events &= (u8)~MB_ABSOLUTE;
        pull_absolute(x, mailbox.x);
        pull_absolute(y, mailbox.y);
    }
    return take_mailbox_presses();
}

static void record_callback(const RDCU_MOUSE_REPORT *event, u8 previous)
{
    RDCU_MOUSE_REGS regs;

    assert(callback_calls < sizeof(delivered_pointer) / sizeof(delivered_pointer[0]));
    rdcu_mouse_callback_regs(event, previous, &regs);
    delivered_buttons[callback_calls] = regs.cx;
    delivered_pointer[callback_calls++] = *event;
}

/* The fake services overwrite the client frame while switched and on call. */
struct mouse_client {
    unsigned status, frame, saved, depth, invoked;
    unsigned invalid, steps;
    int refuse_pm, reenter, transfer_to_dos;
    RDCU_MOUSE_REPORT *capture;
    const RDCU_MOUSE_REPORT *incoming;
    unsigned incoming_count, repeat_reports;
    const RDCU_MOUSE_REPORT *replacement;
    int stable_report, retire_in_call;
};

static const RDCU_VMOUSE_EXEC mouse_exec;
static void mouse_owner_event(struct vm *owner);
static void system_vm_event(int refuse_pm);

static void mouse_save(void *context)
{
    struct mouse_client *client = context;
    client->saved = client->frame;
    client->steps = client->steps * 10 + 1;
}

static u32 mouse_status(void *context)
{
    return ((struct mouse_client *)context)->status;
}

static void mouse_pm(void *context)
{
    struct mouse_client *client = context;
    if (!client->refuse_pm)
        client->status |= 0x20;
    client->frame = 21;
    client->steps = client->steps * 10 + 2;
}

static void mouse_begin(void *context)
{
    struct mouse_client *client = context;
    ++client->depth;
    client->steps = client->steps * 10 + 3;
}

static void mouse_call(void *context, u16 selector, u16 offset, const RDCU_MOUSE_REPORT *report, u8 previous)
{
    struct mouse_client *client = context;
    client->invalid += !(client->status & 0x20) || client->depth != 1 ||
                       selector != 0x87 || offset != 0x1234;
    ++client->invoked;
    if (client->capture)
        *client->capture = *report;
    else
        record_callback(report, previous);
    if (client->incoming_count) {
        RDCU_MOUSE_REPORT before = *report;
        unsigned i;

        for (i = 0; i < client->incoming_count; ++i)
            pointer_input(&client->incoming[i]);
        client->incoming_count = 0;
        client->stable_report = report->buttons == before.buttons &&
            report->x == before.x && report->y == before.y &&
            report->wheel == before.wheel && report->pan == before.pan &&
            report->absolute == before.absolute &&
            mouse_callback.source.delivered == previous;
    }
    if (client->repeat_reports) {
        --client->repeat_reports;
        pointer_input(report);
    }
    if (client->transfer_to_dos) {
        mouse_owner_event(&dos_vm);
        system_vm_event(0);
    }
    if (client->retire_in_call == 1)
        mouse_pm_entry(&system_vm, 2, 0, 0);
    if (client->retire_in_call == 2)
        rdcu_mouse_teardown(&mouse_callback);
    client->frame = 42;
    client->steps = client->steps * 10 + 4;
    if (client->reenter) {
        client->reenter = 0;
        rdcu_vmouse_deliver(&mouse_callback, mouse_callback.generation,
                            &mouse_exec, client);
    }
}

static void mouse_end(void *context)
{
    struct mouse_client *client = context;
    --client->depth;
    client->steps = client->steps * 10 + 5;
}

static void mouse_v86(void *context)
{
    struct mouse_client *client = context;
    client->status &= ~0x20U;
    client->frame = 86;
    client->steps = client->steps * 10 + 6;
}

static void mouse_restore(void *context)
{
    struct mouse_client *client = context;
    client->frame = client->saved;
    client->steps = client->steps * 10 + 7;
    if (client->replacement) {
        mouse_pm_entry(&system_vm, 2, 0, 0);
        mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
        pointer_input(client->replacement);
    }
}

static const RDCU_VMOUSE_EXEC mouse_exec = {
    mouse_save, mouse_status, mouse_pm, mouse_begin, mouse_call,
    mouse_end, mouse_v86, mouse_restore
};

static void test_callback_execution(void)
{
    static const RDCU_MOUSE_REPORT press = {0, 0, 0, 0, 1, 0};
    static const RDCU_MOUSE_REPORT release = {0};
    RDCU_MOUSE_REPORT captured;
    u32 retired, current;
    struct mouse_client client = {0};

    reset_pointer_fixture();
    client.frame = 15;
    client.refuse_pm = 1;
    client.capture = &captured;

    rdcu_vmouse_register(&mouse_callback, 0x87, 0x1234);
    retired = mouse_callback.generation;
    rdcu_vmouse_register(&mouse_callback, 0, 0);
    rdcu_vmouse_register(&mouse_callback, 0x87, 0x1234);
    current = mouse_callback.generation;
    rdcu_mouse_report(&mouse_callback.source, &press, pointer_log);
    rdcu_mouse_report(&mouse_callback.source, &release, pointer_log);
    check(!rdcu_vmouse_deliver(&mouse_callback, retired, &mouse_exec, &client) &&
          !client.steps, "retired event cannot call a replacement registration");
    client.steps = 0;
    check(!rdcu_vmouse_deliver(&mouse_callback, current, &mouse_exec, &client) &&
          client.steps == 127 && !client.invoked && client.frame == 15 && !client.status,
          "failed PM transition preserves V86 frame and makes no call");
    client.steps = 0;
    client.refuse_pm = 0;
    check(rdcu_vmouse_deliver(&mouse_callback, current, &mouse_exec, &client) &&
          !client.invalid && client.invoked == 1 && client.steps == 1234567 && !client.depth && client.frame == 15 && !client.status,
          "V86 callback switches before nesting and restores mode before frame");
    client.steps = 0;
    client.status = 0x20;
    check(rdcu_vmouse_deliver(&mouse_callback, current, &mouse_exec, &client) &&
          client.steps == 13457 && client.status == 0x20 && client.frame == 15,
          "already PM callback never changes execution mode");
}

static void test_nested_callback(void)
{
    static const RDCU_MOUSE_REPORT motion = {1, 0, 0, 0, 0, 0};
    static const RDCU_MOUSE_REPORT press = {0, 0, 0, 0, 1, 0};
    RDCU_MOUSE_REPORT captured;
    struct mouse_client client = {0};

    reset_pointer_fixture();
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    pointer_input(&motion);
    rdcu_mouse_report(&mouse_callback.source, &press, pointer_log);
    client.capture = &captured;
    client.reenter = 1;
    check(rdcu_vmouse_deliver(&mouse_callback, posted_generation, &mouse_exec, &client) &&
          !client.invalid && client.invoked == 1,
          "one PM callback and no recursive nested execution");
}

static void run_mouse_post(struct mouse_client *client)
{
    if (callback_pending)
        rdcu_mouse_dispatch(&mouse_callback, scheduled, &mouse_exec, client, schedule_callback);
}

static void system_vm_event(int refuse_pm)
{
    struct mouse_client client = {0};

    client.refuse_pm = refuse_pm;
    run_mouse_post(&client);
}

static void stale_mouse_event(RDCU_MOUSE_POST event)
{
    struct mouse_client client = {0};

    rdcu_mouse_dispatch(&mouse_callback, event, &mouse_exec, &client, schedule_callback);
}

static void mouse_owner_event(struct vm *owner)
{
    rdcu_mouse_owner(&mouse_callback, &dos_route,
                     owner == &system_vm ? RDCU_MOUSE_WINDOWS :
                     owner == &dos_vm ? RDCU_MOUSE_DOS : RDCU_MOUSE_NO_OWNER,
                     schedule_callback);
}

static void test_mouse_ownership(void)
{
    static const RDCU_MOUSE_REPORT press = {0, 0, 0, 0, 1, 0};
    static const RDCU_MOUSE_REPORT held = {8, 9, 2, 3, 1, 0};
    static const RDCU_MOUSE_REPORT tablet = {12, 34, 1, 0, 1, 1};
    static const RDCU_MOUSE_REPORT release = {0};

    reset_pointer_fixture();
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    pointer_input(&press);
    system_vm_event(0);
    pointer_input(&held);
    mouse_owner_event(&dos_vm);
    system_vm_event(0);
    check(callback_calls == 2 && delivered_buttons[1] == 0x0100 &&
          !delivered_pointer[1].x && !delivered_pointer[1].y &&
          !delivered_pointer[1].wheel && !delivered_pointer[1].pan &&
          !mouse_callback.source.delivered && !mailbox.buttons,
          "leaving Windows releases its held button without queued motion");

    reset_pointer_fixture();
    mouse_owner_event(&dos_vm);
    pointer_input(&tablet);
    mouse_owner_event(&system_vm);
    system_vm_event(0);
    check(!mailbox.buttons && !mailbox.events && !mailbox.wheel &&
          !mouse_callback.source.delivered && !callback_calls,
          "leaving DOS releases its held button without a physical release");

    /* Both producers reported a release, with more input still unread. */
    reset_pointer_fixture();
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    pointer_input(&press);
    pointer_input(&release);
    system_vm_event(0);
    pointer_input(&held);
    mouse_owner_event(&dos_vm);
    pointer_input(&tablet);
    pointer_input(&release);
    mouse_owner_event(&system_vm);
    system_vm_event(0);
    check(callback_calls == 2 && delivered_buttons[1] == 0x0100 &&
          !mouse_callback.source.count && !callback_pending &&
          !mailbox.buttons && !mailbox.events && !mailbox.wheel,
          "returning to either released owner discards unread input");
}

static void test_release_pm_retry(void)
{
    static const RDCU_MOUSE_REPORT press = {0, 0, 0, 0, 1, 0};
    int i, schedules, bounded = 1;

    reset_pointer_fixture();
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    pointer_input(&press);
    system_vm_event(0);
    mouse_owner_event(&dos_vm);
    schedules = callback_schedules;
    for (i = 0; i < 32; ++i) {
        system_vm_event(1);
        system_vm_event(1);
        bounded &= !callback_pending && callback_schedules == schedules + i &&
                   mouse_callback.release_pending && callback_calls == 1;
        rdcu_mouse_pm_eligible(&mouse_callback, schedule_callback);
        bounded &= callback_pending && callback_schedules == schedules + i + 1 &&
                   posted_generation == mouse_callback.generation;
    }
    check(bounded && mouse_callback.owner == RDCU_MOUSE_DOS && mouse_callback.source.delivered == 1,
          "repeated PM refusal waits for a new eligibility signal before each retry");
    system_vm_event(0);
    check(callback_calls == 2 && delivered_buttons[1] == 0x0100 &&
          !mouse_callback.source.delivered && !callback_pending,
          "qualified System VM event retries the release while DOS owns the pointer");
}

static void test_release_during_callback(void)
{
    static const RDCU_MOUSE_REPORT press = {0, 0, 0, 0, 1, 0};
    struct mouse_client client = {0};

    reset_pointer_fixture();
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    pointer_input(&press);
    client.transfer_to_dos = 1;
    run_mouse_post(&client);
    check(mouse_callback.owner == RDCU_MOUSE_DOS && callback_calls == 1 && !mouse_callback.active &&
          mouse_callback.source.delivered == 1 && callback_pending &&
          callback_schedules == 3 && posted_generation == mouse_callback.generation,
          "callback unwind posts a fresh event after the nested release dispatch");
    system_vm_event(0);
    check(callback_calls == 2 && delivered_buttons[1] == 0x0100 &&
          !mouse_callback.source.delivered && !callback_pending,
          "deferred release reconciles the button from the active callback once");
}

static void test_release_event_rollover(void)
{
    static const RDCU_MOUSE_REPORT press = {0, 0, 0, 0, 1, 0};
    struct mouse_client client = {0};

    reset_pointer_fixture();
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    mouse_callback.event_number = ~(u32)0;
    pointer_input(&press);
    client.transfer_to_dos = 1;
    run_mouse_post(&client);
    check(mouse_callback.owner == RDCU_MOUSE_DOS && callback_calls == 1 &&
          mouse_callback.source.delivered == 1 && callback_pending &&
          callback_schedules == 3 && posted_event == 3,
          "wrapped event stops at the Windows to DOS ownership fence");
    system_vm_event(0);
    check(callback_calls == 2 && delivered_buttons[1] == 0x0100 &&
          !mouse_callback.source.delivered && !callback_pending,
          "successor after event rollover delivers the release once");
}

static void test_delivery_budget(void)
{
    static const RDCU_MOUSE_REPORT motion = {1, 0, 0, 0, 0, 0};
    struct mouse_client client = {0};
    RDCU_MOUSE_POST first;
    u32 generation;

    reset_pointer_fixture();
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    pointer_input(&motion);
    first = scheduled;
    generation = posted_generation;
    client.repeat_reports = 2 * MOUSE_EVENT_DELIVERIES;
    run_mouse_post(&client);
    check(callback_calls == MOUSE_EVENT_DELIVERIES && !client.invalid &&
          !client.depth && mouse_callback.source.count == 1 && callback_pending &&
          callback_schedules == 2 && posted_event != first.id &&
          posted_generation == generation,
          "continuous callback input yields and posts a continuation");
    stale_mouse_event(first);
    run_mouse_post(&client);
    check(callback_calls == 2 * MOUSE_EVENT_DELIVERIES &&
          mouse_callback.source.count == 1 && callback_pending &&
          callback_schedules == 3 && posted_generation == generation,
          "continuation uses the same delivery budget and registration");
    run_mouse_post(&client);
    check(callback_calls == 2 * MOUSE_EVENT_DELIVERIES + 1 &&
          !mouse_callback.source.count && !callback_pending &&
          callback_schedules == 3,
          "last continuation drains the remaining report without another post");
}

static void test_release_fences(void)
{
    static const RDCU_MOUSE_REPORT press = {0, 0, 0, 0, 1, 0};
    static const RDCU_MOUSE_REPORT next = {0, 0, 0, 0, 2, 0};
    RDCU_MOUSE_POST outgoing;

    reset_pointer_fixture();
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    pointer_input(&press);
    system_vm_event(0);
    mouse_owner_event(&dos_vm);
    outgoing = scheduled;
    mouse_callback.event_number = outgoing.id - 1;
    mouse_owner_event(&system_vm);
    pointer_input(&next);
    stale_mouse_event(outgoing);
    check(outgoing.id == scheduled.id && callback_calls == 1 && callback_pending &&
          mouse_callback.release_pending,
          "stale release event cannot dispatch into a newer ownership interval");
    system_vm_event(0);
    check(callback_calls == 3 && delivered_buttons[1] == 0x0100 &&
          delivered_buttons[2] == 0x0002 && !callback_pending,
          "current event releases old buttons before delivering new input");

    mouse_owner_event(&dos_vm);
    outgoing = scheduled;
    mouse_pm_entry(&system_vm, 2, 0, 0);
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    stale_mouse_event(outgoing);
    check(!mouse_callback.release_pending && !callback_pending && callback_calls == 3,
          "retiring the registration cancels its pending ownership release");
}

static void test_mouse_pm_caller(void)
{
    u32 generation;

    reset_pointer_fixture();
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    generation = mouse_callback.generation;
    check(!mouse_pm_entry(&dos_vm, 1, 0x97, 0x4321) &&
          mouse_callback.selector == 0x87 && mouse_callback.offset == 0x1234 &&
          mouse_callback.generation == generation,
          "DOS caller cannot register while Windows owns the pointer");
    check(!mouse_pm_entry(&dos_vm, 2, 0, 0) &&
          mouse_callback.selector == 0x87 && mouse_callback.offset == 0x1234 &&
          mouse_callback.generation == generation,
          "DOS caller cannot disable while Windows owns the pointer");
    mouse_owner_event(&dos_vm);
    check(mouse_pm_entry(&system_vm, 2, 0, 0) &&
          !mouse_callback.selector && !mouse_callback.offset &&
          mouse_callback.generation != generation,
          "System VM can disable while DOS owns the pointer");
}

static void test_callback_disable(void)
{
    static const RDCU_MOUSE_REPORT press = {0, 0, 0, 0, 1, 0};
    static const RDCU_MOUSE_REPORT release = {0};
    RDCU_MOUSE_POST retired;
    u32 generation;

    reset_pointer_fixture();
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    generation = mouse_callback.generation;
    pointer_input(&press);
    system_vm_event(0);
    pointer_input(&release);
    retired = scheduled;
    check(mouse_callback.source.delivered == 1 && mouse_callback.source.count &&
          callback_pending, "Disable starts with a delivered press and pending release");
    check(mouse_pm_entry(&system_vm, 2, 0xbeef, 0xabcd) &&
          !mouse_callback.selector && !mouse_callback.offset && !callback_pending &&
          !mouse_callback.source.count && !mouse_callback.source.delivered &&
          !mouse_callback.source.queue_buttons && mouse_callback.generation != generation,
          "System VM PM Disable retires the callback and clears its input state");
    stale_mouse_event(retired);
    check(callback_calls == 1, "Disable prevents a posted event from calling Windows");
    pointer_input(&press);
    check(!callback_pending && !mouse_callback.source.count && callback_schedules == 2,
          "Disable prevents new reports from queuing or posting");
}

static void test_system_vm_teardown(void)
{
    static const RDCU_MOUSE_REPORT press = {0, 0, 0, 0, 1, 0};
    static const RDCU_MOUSE_REPORT release = {0};
    static const RDCU_MOUSE_REPORT next = {5, 0, 0, 0, 2, 0};
    RDCU_MOUSE_POST retired;
    u32 generation;

    reset_pointer_fixture();
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    pointer_input(&press);
    system_vm_event(0);
    pointer_input(&release);
    retired = scheduled;
    generation = posted_generation;
    check(mouse_callback.source.delivered == 1 &&
          mouse_callback.source.count && callback_pending,
          "System VM teardown starts with a live callback and work pending");
    rdcu_mouse_teardown(&mouse_callback);
    stale_mouse_event(retired);
    check(!mouse_callback.selector && !mouse_callback.offset &&
          mouse_callback.generation != generation && !callback_pending &&
          !mouse_callback.source.count && !mouse_callback.source.delivered &&
          !mouse_callback.source.queue_buttons && !mouse_callback.release_pending &&
          callback_calls == 1,
          "System VM teardown retires pending work and rejects its old dispatch");
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    check(!mouse_callback.source.count && !mouse_callback.source.delivered &&
          !callback_pending, "replacement System VM starts empty and all-up");
    pointer_input(&next);
    stale_mouse_event(retired);
    system_vm_event(0);
    check(callback_calls == 2 && delivered_buttons[1] == 0x0002 &&
          delivered_pointer[1].x == 5 && !callback_pending,
          "replacement System VM delivers only its own first report");
}

static void test_retire_in_call(void)
{
    static const RDCU_MOUSE_REPORT press = {0, 0, 0, 0, 1, 0};
    int how;

    for (how = 1; how <= 2; ++how) {
        struct mouse_client client = {0};

        reset_pointer_fixture();
        mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
        pointer_input(&press);
        client.retire_in_call = how;
        run_mouse_post(&client);
        check(client.invoked == 1 && !client.depth && !client.status &&
              !mouse_callback.active && !mouse_callback.selector && !callback_pending &&
              !mouse_callback.source.delivered && !mouse_callback.source.count,
              how == 1 ? "Disable during the Windows callback leaves it retired after unwind" :
                         "teardown during the Windows callback leaves it retired after unwind");
    }
}

static void test_posted_generation(void)
{
    static const RDCU_MOUSE_REPORT old = {9, 0, 0, 0, 1, 0};
    static const RDCU_MOUSE_REPORT replacement = {5, 0, 0, 0, 2, 0};
    RDCU_MOUSE_POST retired;

    reset_pointer_fixture();
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    pointer_input(&old);
    retired = scheduled;
    mouse_pm_entry(&system_vm, 2, 0, 0);
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    mouse_callback.event_number = ~(u32)0;
    pointer_input(&replacement);
    stale_mouse_event(retired);
    check(retired.id == scheduled.id && !callback_calls && callback_pending && mouse_callback.source.count == 1 &&
          posted_generation == mouse_callback.generation,
          "stale posted event leaves the replacement event pending");
    system_vm_event(0);
    check(callback_calls == 1 && delivered_pointer[0].x == 5 && delivered_buttons[0] == 2 &&
          !callback_pending, "replacement event delivers its own report once");
}

/* The interrupt posts a poll. The fixture supplies the sample at event time. */
static void mouse_poll_event(int *poll_pending, const RDCU_MOUSE_REPORT *sample)
{
    if (*poll_pending) {
        *poll_pending = 0;
        pointer_input(sample);
        system_vm_event(0);
    }
}

static void test_mouse_interrupt(void)
{
    static const RDCU_MOUSE_REPORT press = {5, -2, 1, 0, 1, 0};
    RDCU_MOUSE_BLOCK before;
    int poll_pending = 0, deferred;

    reset_pointer_fixture();
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    before = mailbox;
    rdcu_mouse_interrupt(&poll_pending);
    deferred = poll_pending && !pointer_reports && !callback_pending && !callback_calls &&
               !memcmp(&mailbox, &before, sizeof(mailbox));
    mouse_poll_event(&poll_pending, &press);
    check(!poll_pending && pointer_reports == 1 && callback_calls == 1 &&
          delivered_pointer[0].x == 5 && !mailbox.sequence,
          "mouse poll event delivers a System VM callback");

    mouse_owner_event(&dos_vm);
    system_vm_event(0);
    rdcu_mouse_interrupt(&poll_pending);
    check(deferred && poll_pending && pointer_reports == 1 && callback_calls == 2 &&
          !memcmp(&mailbox, &before, sizeof(mailbox)),
          "mouse interrupt only posts work for either owner");
    mouse_poll_event(&poll_pending, &press);
    check(!poll_pending && pointer_reports == 2 && callback_calls == 2 &&
          mailbox.sequence == 1 && mailbox.dx == 5 && mailbox.wheel == 1,
          "mouse poll event writes the owning DOS mailbox");
}

static void test_keys(void)
{
    static const u8 right_ctrl[] = {0xe0, 0x1d, 0xe0, 0x9d};
    unsigned i;
    focus = &dos_vm;
    last_leds = -1;
    force_room = sizeof(accepted);
    rdcu_key_event(0, 0xe4, 0);
    rdcu_key_event(0, 0xe4, 1);
    check(keys.queued && force_calls == 0, "input queues without calling VKD");
    global_event();
    check(force_calls == 0 && keys.queued == 4, "held until Ready");
    ready = 1;
    dos_vm.status = VM_CREATING;
    global_event();
    check(force_calls == 0 && keys.queued == 4, "held while focus is creating");
    dos_vm.status = VM_NOT_EXECUTABLE;
    global_event();
    check(force_calls == 0 && keys.queued == 4, "held while focus cannot execute");
    focus = NULL;
    global_event();
    check(force_calls == 0 && keys.queued == 4, "held without a focus VM");
    focus = &system_vm;
    force_room = 0;
    global_event();
    check(force_calls == 1 && keys.queued == 4 && accepted_count == 0, "VKD full retains all bytes");
    force_room = 3;
    global_event();
    check(force_calls == 5 && keys.queued == 1 && accepted_count == 3, "VKD short accept retains suffix");
    force_room = sizeof(accepted);
    global_event();
    check(force_calls == 6 && !outside_event && forced_vm == &system_vm,
          "VKD called only from the global event for current focus");
    check(accepted_count == sizeof(right_ctrl) &&
          !memcmp(accepted, right_ctrl, sizeof(right_ctrl)), "exact set-1 bytes after retry");
    global_event();
    check(force_calls == 6, "successful drain does not replay bytes");

    accepted_count = 0;
    for (i = 0; i < 7; ++i) {
        rdcu_key_event(0, 4, 0);
        rdcu_key_event(0, 4, 1);
    }
    rdcu_key_event(0, 4, 0);
    rdcu_key_event(0, 0x4f, 0);            /* E0 4D and its break must fit. */
    rdcu_key_event(0, 0x4f, 1);            /* Its refused make has no break. */
    check(keys.queued == sizeof(key_queue) - 1, "full queue drops the whole key");
    check(keys.queued == sizeof(key_queue) - 1 && force_calls == 6 && !outside_event,
          "ready input still waits for the global event");
    global_event();
    check(accepted_count == sizeof(key_queue) - 1 && accepted[14] == 0x1e,
          "full queue leaves the earlier bytes intact");
}

static void test_key_breaks(void)
{
    unsigned i;

    keys.queued = keys.reserved = keys.repeat = accepted_count = 0;
    memset(keys.down, 0, sizeof(keys.down));
    memset(keys.held, 0, sizeof(keys.held));
    ready = 1;
    focus = &dos_vm;
    dos_vm.status = VM_CREATING;
    force_room = sizeof(accepted);
    rdcu_key_event(0, 0xe1, 0);
    for (i = 0; i < 20; ++i)
        rdcu_key_event(0, 4, 0);
    rdcu_key_event(0, 4, 1);
    rdcu_key_event(0, 0xe1, 1);
    global_event();
    dos_vm.status = 0;
    global_event();
    check(accepted_count >= 4 && accepted[0] == 0x2a && accepted[1] == 0x1e &&
          accepted[accepted_count - 2] == 0x9e && accepted[accepted_count - 1] == 0xaa,
          "repeat flood keeps the key and modifier breaks in order");
}

static void test_shared_key(void)
{
    keys.queued = keys.reserved = keys.repeat = accepted_count = 0;
    memset(keys.down, 0, sizeof(keys.down));
    memset(keys.held, 0, sizeof(keys.held));
    ready = 1;
    focus = &dos_vm;
    dos_vm.status = 0;
    force_room = sizeof(accepted);
    rdcu_key_event(0, 0x31, 0);
    rdcu_key_event(0, 0x32, 0);
    rdcu_key_event(0, 0x31, 1);
    global_event();
    check(accepted_count == 1 && accepted[0] == 0x2b && keys.reserved == 1,
          "shared scan code stays down for the second HID usage");
    rdcu_key_event(0, 0x32, 0);
    global_event();
    rdcu_key_event(0, 0x32, 1);
    global_event();
    check(accepted_count == 3 && accepted[0] == 0x2b && accepted[1] == 0x2b &&
          accepted[2] == 0xab && !keys.reserved,
          "surviving HID usage can repeat and releases the shared scan code");
    rdcu_key_event(0, 0x31, 0);
    global_event();
    rdcu_key_event(0, 0x32, 0);
    global_event();
    rdcu_key_event(0, 0x32, 1);
    rdcu_key_event(0, 0x31, 1);
    global_event();
    check(accepted_count == 5 && accepted[3] == 0x2b && accepted[4] == 0xab,
          "second HID usage is independent even after the first make drains");
}

static void test_shared_source(void)
{
    keys.queued = keys.reserved = keys.repeat = accepted_count = 0;
    memset(keys.down, 0, sizeof(keys.down));
    memset(keys.held, 0, sizeof(keys.held));
    ready = 1;
    focus = &dos_vm;
    dos_vm.status = 0;
    force_room = sizeof(accepted);

    rdcu_key_event(0, 4, 0);
    global_event();
    rdcu_key_event(1, 4, 0);
    global_event();
    rdcu_key_event(0, 4, 1);
    global_event();
    check(accepted_count == 1 && accepted[0] == 0x1e && keys.reserved == 1,
          "A stays down while the second keyboard still holds it");

    rdcu_key_event(1, 4, 0);
    global_event();
    check(accepted_count == 2 && accepted[1] == 0x1e && keys.reserved == 1,
          "the second keyboard can repeat A");
    rdcu_key_event(1, 4, 1);
    global_event();
    check(accepted_count == 3 && accepted[2] == 0x9e && !keys.reserved,
          "the second keyboard sends the only A break");
}

/* Model the class host's detach callback and subsequent slot retirement. */
struct RdcuClInst {
    int held;
};

struct RdcuClHost {
    RDCUCL_INST *inst;
};

struct RdcuDev {
    RDCUCL_HOST *hid;
};

const RDCUCL_CLASS RdcuHidClass = {0};

RDCU_U32 RdcuSvcAtomicXchg(volatile RDCU_U32 *word, RDCU_U32 value)
{
    RDCU_U32 previous = *word;
    *word = value;
    return previous;
}

RDCUCL_STATUS RdcuClChAttach(const RDCUCL_CLASS *cls, ULONG flags, RDCU_HOST *host,
                            RDCU_DEV *dev, const UCHAR *iface, const UCHAR *end,
                            RDCUCL_HOST **instance_host)
{
    (void)flags;
    (void)host;
    (void)iface;
    (void)end;
    assert(cls == &RdcuHidClass);
    *instance_host = dev->hid;
    return RDCUCL_OK;
}

RDCUCL_INST *RdcuClChInst(const RDCUCL_HOST *host)
{
    return host->inst;
}

void RdcuHidInfo(RDCUCL_INST *inst, RDCUHID_INFO *info)
{
    (void)inst;
    memset(info, 0, sizeof(*info));
    info->Kind = RDCUHID_KEYBOARD;
}

void RdcuHidSetLeds(RDCUCL_INST *inst, ULONG indicators)
{
    (void)inst;
    (void)indicators;
}

void RdcuHidSetTypematic(RDCUCL_INST *inst, ULONG delay, ULONG rate)
{
    (void)inst;
    (void)delay;
    (void)rate;
}

static void hid_a(RDCUCL_HOST *host, USHORT flags)
{
    USB_KEY_EVENT event;

    event.Usage = 4;
    event.Flags = flags;
    host->inst->held = flags == UKEY_MAKE;
    RdcuHidKeys(host, &event, 1);
}

void RdcuClChDetach(const RDCUCL_CLASS *cls, RDCU_DEV *dev)
{
    assert(cls == &RdcuHidClass);
    if (dev->hid->inst->held)
        hid_a(dev->hid, UKEY_BREAK);
    HidSourceDone(dev->hid);
}

static void test_hid_detach_source(void)
{
    static RDCUCL_INST first_inst, second_inst, replacement_inst;
    static RDCUCL_HOST first = {&first_inst}, second = {&second_inst};
    static RDCUCL_HOST replacement = {&replacement_inst};
    static RDCU_DEV first_dev = {&first}, second_dev = {&second};
    static RDCU_DEV replacement_dev = {&replacement};

    keys.queued = keys.reserved = keys.repeat = accepted_count = 0;
    memset(keys.down, 0, sizeof(keys.down));
    memset(keys.held, 0, sizeof(keys.held));
    ready = 1;
    focus = &dos_vm;
    dos_vm.status = 0;
    force_room = sizeof(accepted);

    assert(HidAttach(NULL, &first_dev, NULL, NULL) == RDCUCL_OK);
    assert(HidAttach(NULL, &second_dev, NULL, NULL) == RDCUCL_OK);
    hid_a(&first, UKEY_MAKE);
    hid_a(&second, UKEY_MAKE);
    global_event();
    check(accepted_count == 1 && accepted[0] == 0x1e && keys.held[0x1e] == 2,
          "two HID hosts share one A make");

    hid_a(&first, UKEY_BREAK);
    global_event();
    check(accepted_count == 1 && keys.held[0x1e] == 1 && keys.reserved == 1,
          "A remains held by the second HID host");

    HidDetach(&second_dev);
    global_event();
    check(accepted_count == 2 && accepted[1] == 0x9e && !keys.reserved && !keys.held[0x1e],
          "HID detach delivers the final A break");

    assert(HidAttach(NULL, &replacement_dev, NULL, NULL) == RDCUCL_OK);
    hid_a(&second, UKEY_MAKE);
    global_event();
    check(accepted_count == 2 && !keys.reserved, "retired HID host no longer routes keys");
    hid_a(&replacement, UKEY_MAKE);
    global_event();
    check(accepted_count == 3 && accepted[2] == 0x1e && keys.down[1][0] == (1U << 4),
          "replacement HID host makes A in the freed slot");
    hid_a(&replacement, UKEY_BREAK);
    global_event();
    check(accepted_count == 4 && accepted[3] == 0x9e && !keys.reserved && !keys.down[1][0],
          "replacement HID host releases A from the reused slot");
    HidDetach(&replacement_dev);
    HidDetach(&first_dev);
}

static void test_repeat_eviction(void)
{
    static const u8 expected[] = {
        0x2a, 0x1e, 0x30, 0x2e, 0x20, 0x12, 0x21, 0x22, 0x23,
        0xa3, 0xa2, 0xa1, 0x92, 0xa0, 0xae, 0xb0, 0x9e, 0xaa
    };
    unsigned usage;
    int pending, admitted;

    keys.queued = keys.reserved = keys.repeat = accepted_count = 0;
    memset(keys.down, 0, sizeof(keys.down));
    memset(keys.held, 0, sizeof(keys.held));
    ready = 1;
    focus = &dos_vm;
    dos_vm.status = 0;
    force_room = sizeof(accepted);
    rdcu_key_event(0, 0xe1, 0);
    rdcu_key_event(0, 4, 0);
    global_event();
    force_room = 0;
    rdcu_key_event(0, 4, 0);
    global_event();
    pending = keys.queued == 1 && keys.repeat == 1 && keys.reserved == 2;
    for (usage = 5; usage <= 11; ++usage)
        rdcu_key_event(0, usage, 0);
    admitted = keys.queued == 7 && !keys.repeat && keys.reserved == 9;
    for (usage = 11; usage >= 4; --usage)
        rdcu_key_event(0, usage, 1);
    rdcu_key_event(0, 0xe1, 1);
    force_room = sizeof(accepted);
    global_event();
    check(pending && admitted && !keys.reserved && accepted_count == sizeof(expected) &&
          memcmp(accepted, expected, sizeof(expected)) == 0,
          "admission evicts the refused repeat and preserves reserved breaks in order");
}

static void test_hotkeys(void)
{
    static const u8 codes[] = {
        0x38, 0x0f, 0x8f, 0xb8,               /* Alt+Tab */
        0x1d, 0x01, 0x81, 0x9d,               /* Ctrl+Esc */
        0x38, 0x1c, 0x9c, 0xb8,               /* Alt+Enter */
        0x1d, 0x38, 0xe0, 0x53, 0xe0, 0xd3, 0xb8, 0x9d
    };
    ready = 1;
    focus = &system_vm;
    keys.queued = keys.reserved = keys.repeat = accepted_count = 0;
    memset(keys.down, 0, sizeof(keys.down));
    memset(keys.held, 0, sizeof(keys.held));
    rdcu_key_event(0, 0xe2, 0);
    rdcu_key_event(0, 0x2b, 0);
    rdcu_key_event(0, 0x2b, 1);
    rdcu_key_event(0, 0xe2, 1);
    rdcu_key_event(0, 0xe0, 0);
    rdcu_key_event(0, 0x29, 0);
    rdcu_key_event(0, 0x29, 1);
    rdcu_key_event(0, 0xe0, 1);
    rdcu_key_event(0, 0xe2, 0);
    rdcu_key_event(0, 0x28, 0);
    rdcu_key_event(0, 0x28, 1);
    rdcu_key_event(0, 0xe2, 1);
    /* Model VKD accepting the first two chords and the Alt+Enter make.
       A focus change between global events must not replay accepted bytes. */
    force_room = 10;
    global_event();
    check(accepted_count == 10 && keys.queued == 2, "VKD may accept a hot-key make before overflow");
    focus = &dos_vm;
    dos_vm.status = VM_CREATING;
    global_event();
    check(accepted_count == 10 && keys.queued == 2, "hot-key focus switch holds the queued releases");
    dos_vm.status = 0;
    rdcu_key_event(0, 0xe0, 0);
    rdcu_key_event(0, 0xe2, 0);
    rdcu_key_event(0, 0x4c, 0);
    rdcu_key_event(0, 0x4c, 1);
    rdcu_key_event(0, 0xe2, 1);
    rdcu_key_event(0, 0xe0, 1);
    force_room = sizeof(accepted);
    global_event();
    check(forced_vm == &dos_vm && accepted_count == sizeof(codes) &&
          !memcmp(accepted, codes, sizeof(codes)), "VKD receives hot-key bytes in order");
}

static void test_system_keys(void)
{
    static const u8 codes[] = {
        0x1d, 0xe1, 0x1d, 0x45, 0xe1, 0x9d, 0xc5, 0x9d,
        0x38, 0x54, 0xb8, 0xd4
    };
    ready = 1;
    focus = &dos_vm;
    keys.queued = keys.reserved = keys.repeat = accepted_count = 0;
    memset(keys.down, 0, sizeof(keys.down));
    memset(keys.held, 0, sizeof(keys.held));
    force_room = sizeof(accepted);
    rdcu_key_event(0, 0xe0, 0);
    rdcu_key_event(0, 0x48, 0);
    rdcu_key_event(0, 0x48, 1);
    rdcu_key_event(0, 0xe0, 1);
    rdcu_key_event(0, 0xe2, 0);
    rdcu_key_event(0, 0x46, 0);
    rdcu_key_event(0, 0xe2, 1);
    rdcu_key_event(0, 0x46, 1);
    global_event();
    check(accepted_count == sizeof(codes) && !memcmp(accepted, codes, sizeof(codes)),
          "Ctrl+Pause and Alt+Print Screen retain DOS set-1 sequences");
}

static void test_leds(void)
{
    int before = led_updates;

    ready = 1;
    focus = &dos_vm;
    last_leds = -1;
    keys.queued = 0;
    system_vm.low_memory[SHIFT_BYTE] = 0x20;
    dos_vm.low_memory[SHIFT_BYTE] = 0x51;
    dos_vm.status = VM_NOT_EXECUTABLE;
    global_event();
    check(led_updates == before, "no LED read from a blocked focus VM");
    dos_vm.status = 0;
    global_event();
    check(last_leds == 6 && led_updates == before + 1, "focus VM Caps and Scroll LEDs");
    dos_vm.low_memory[SHIFT_BYTE] = 0x5f;
    global_event();
    check(led_updates == before + 1, "non-lock shift bits do not resend LEDs");
    dos_vm.low_memory[SHIFT_BYTE] = 0x40;
    global_event();
    check(last_leds == 2 && led_updates == before + 2, "Caps Lock alone sets LED bit 1");
    dos_vm.low_memory[SHIFT_BYTE] = 0x10;
    global_event();
    check(last_leds == 4 && led_updates == before + 3, "Scroll Lock alone sets LED bit 2");
    focus = &system_vm;
    global_event();
    check(last_leds == 1 && led_updates == before + 4, "focus change selects new Num Lock state");
    system_vm.low_memory[SHIFT_BYTE] = 0;
    global_event();
    check(last_leds == 0 && led_updates == before + 5, "cleared lock state turns LEDs off");
}

static void test_pointer(void)
{
    RDCU_MOUSE_REPORT event = {23, -34, -2, 3, 17, 0};
    static const RDCU_MOUSE_REPORT second = {-5, 7, 1, -2, 17, 0};
    static const RDCU_MOUSE_REPORT press = {0, 0, 0, 0, 6, 0};
    static const RDCU_MOUSE_REPORT held = {2, 3, 1, -1, 6, 0};
    static const RDCU_MOUSE_REPORT more = {4, -2, -2, 3, 6, 0};
    static const RDCU_MOUSE_REPORT release = {0, 0, 0, 0, 0, 0};
    reset_pointer_fixture();
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    pointer_input(&event);
    check(callback_pending && callback_calls == 0 && mailbox.sequence == 0,
          "System VM callback is deferred without writing the DOS mailbox");
    pointer_input(&second);
    check(callback_pending && callback_schedules == 1 && callback_calls == 0,
          "two reports schedule only one System VM event");
    system_vm_event(0);
    check(callback_calls == 2 && !delivered_pointer[1].absolute &&
          delivered_pointer[0].x == 23 && delivered_pointer[0].y == -34 &&
          delivered_pointer[0].wheel == -2 && delivered_pointer[0].pan == 3 &&
          delivered_pointer[0].buttons == 17 &&
          delivered_pointer[1].x == -5 && delivered_pointer[1].y == 7 &&
          delivered_pointer[1].wheel == 1 && delivered_pointer[1].pan == -2 &&
          delivered_pointer[1].buttons == 17, "System VM delivers edge motion before later relative motion");
    event.x = 0;
    event.y = 65535;
    event.absolute = 1;
    pointer_input(&event);
    system_vm_event(0);
    check(callback_calls == 3 && delivered_pointer[2].absolute &&
          delivered_pointer[2].x == 0 && delivered_pointer[2].y == 65535,
          "System VM callback preserves normalized tablet endpoints");
    pointer_input(&event);
    mouse_pm_entry(&system_vm, 2, 0, 0);
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    system_vm_event(0);
    check(callback_calls == 3 && !mouse_callback.source.count,
          "reregistering does not revive a disabled callback");

    callback_calls = 0;
    pointer_input(&press);
    pointer_input(&held);
    pointer_input(&more);
    pointer_input(&release);
    system_vm_event(1);
    check(!callback_calls && !callback_pending && mouse_callback.source.count &&
          !mouse_callback.source.delivered, "blocked delivery leaves queued drag pending");
    rdcu_mouse_pm_eligible(&mouse_callback, schedule_callback);
    system_vm_event(0);
    check(callback_calls == 3 && delivered_buttons[0] == 0x0006 &&
          delivered_buttons[1] == 0x0606 && delivered_buttons[2] == 0x0600 &&
          delivered_pointer[0].buttons == 6 &&
          delivered_pointer[0].x == 0 && delivered_pointer[1].buttons == 6 &&
          delivered_pointer[2].buttons == 0 && delivered_pointer[2].x == 0,
          "lagging drag delivers press, held motion and release in order");
    check(delivered_pointer[1].x == 6 && delivered_pointer[1].y == 1 &&
          delivered_pointer[1].wheel == -1 && delivered_pointer[1].pan == 2,
          "lagging drag coalesces motion at the held button state");
    system_vm_event(0);
    check(callback_calls == 3, "System VM event does not replay a delivered click");

    mouse_owner_event(&dos_vm);
    offer_generation = 1;
    rdcu_mouse_bind(&dos_route, &mailbox, offer_generation);
    event.x = 9;
    event.y = -11;
    event.wheel = -3;
    event.absolute = 0;
    pointer_input(&event);
    pointer_input(&event);
    system_vm_event(0);
    check(callback_calls == 3 && mailbox.sequence == 2 && mailbox.dx == 18 &&
          mailbox.dy == -22 && mailbox.wheel == -6 && mailbox.buttons == 17 &&
          !(mailbox.events & MB_ABSOLUTE), "DOS owner gets accumulated relative motion and signed wheel");
    check(take_mailbox_presses() == 1, "DOS mailbox read consumes the first press");
    event.x = 32767;                    /* normalized midpoint */
    event.y = 65535;
    event.wheel = 1;
    event.absolute = 1;
    pointer_input(&event);
    check(mailbox.sequence == 3 && (mailbox.events & MB_ABSOLUTE) && mailbox.x == 32767 &&
          mailbox.y == 65535 && mailbox.dx == 18 && mailbox.dy == -22 &&
          mailbox.wheel == -5, "tablet writes normalized position without adding relative motion");
    event.x = 65535;
    event.y = 0;
    event.wheel = 0;
    pointer_input(&event);
    check(mailbox.sequence == 4 && mailbox.x == 65535 && mailbox.y == 0,
          "latest tablet report replaces the full unsigned position");
    pointer_input(&press);
    pointer_input(&release);
    check(mailbox.buttons == 0 && (mailbox.events & MB_PRESSES) == 0x60,
          "DOS mailbox latches a press followed by release");
    check(take_mailbox_presses() == 6 && take_mailbox_presses() == 0 &&
          (mailbox.events & MB_ABSOLUTE), "DOS mailbox clears presses while retaining the absolute flag");
}

static void test_mouse_offer(void)
{
    static const struct {
        unsigned segment, offset, size, phase;
        const char *name;
    } cases[] = {
        {0x0040, 0x0100, 16, OFFER_PREPARED, "accept first conventional byte"},
        {0x0040, 0x00ff, 16, OFFER_PENDING, "reject below conventional memory"},
        {0x9f00, 0x0ff0, 16, OFFER_PREPARED, "accept last conventional byte"},
        {0x9f00, 0x0ff1, 16, OFFER_PENDING, "reject end above conventional memory"},
        {0xffff, 0x0510, 16, OFFER_PENDING, "reject physical address above one megabyte"},
        {0x2000, 0xfff0, 16, OFFER_PREPARED, "accept last segment byte"},
        {0x2000, 0xfff1, 16, OFFER_PENDING, "reject segment wrap"},
        {0x2000, 0x0010, 0, OFFER_PENDING, "reject zero mouse size"},
        {0x2000, 0x0010, 15, OFFER_PENDING, "reject short mouse size"},
        {0x2000, 0x0010, 17, OFFER_PENDING, "reject long mouse size"},
        {0x1010, 0x00f0, 16, OFFER_PREPARED, "accept adjacency before offer"},
        {0x1010, 0x00f1, 16, OFFER_PENDING, "reject overlap at start of offer"},
        {0x1020, 0x0000, 16, OFFER_PENDING, "reject same physical start through a far alias"},
        {0x1000, 0x0240, 16, OFFER_PENDING, "reject overlap inside the offer"},
        /* The offer's end follows the pinned settings count (RDHO_SIZE). */
        {0x1000, 0x0200 + OFFER_SIZE - 1, 16, OFFER_PENDING, "reject overlap at end of offer"},
        {0x1000, 0x0200 + OFFER_SIZE, 16, OFFER_PREPARED, "accept adjacency after offer"},
    };
    unsigned i;

    check(sizeof(mailbox) == MOUSE_SIZE && sizeof(mailbox) == ASM_MOUSE_SIZE &&
          offsetof(RDCU_MOUSE_BLOCK, flags) == ASM_mq_flags &&
          offsetof(RDCU_MOUSE_BLOCK, wheel_control) == ASM_mq_wheelctl &&
          offsetof(RDCU_MOUSE_BLOCK, dx) == ASM_mb_dx &&
          offsetof(RDCU_MOUSE_BLOCK, dy) == ASM_mb_dy &&
          offsetof(RDCU_MOUSE_BLOCK, wheel) == ASM_mb_dz &&
          offsetof(RDCU_MOUSE_BLOCK, buttons) == ASM_mb_btn &&
          offsetof(RDCU_MOUSE_BLOCK, sequence) == ASM_mb_seq &&
          offsetof(RDCU_MOUSE_BLOCK, events) == ASM_mb_flags &&
          offsetof(RDCU_MOUSE_BLOCK, x) == ASM_mb_absx &&
          offsetof(RDCU_MOUSE_BLOCK, y) == ASM_mb_absy,
          "layout 1 size and every field offset match the resident assembly");
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        struct mouse_offer offer = {0};
        prepare_mouse_offer(cases[i].segment, cases[i].offset, cases[i].size, &offer);
        check(offer.phase == cases[i].phase, cases[i].name);
    }
}

static void test_absolute_route(void)
{
    static const RDCU_MOUSE_REPORT tablet = {32768, 65535, -4, 0, 1, 1};
    static const RDCU_MOUSE_REPORT release = {3, -2, 1, 0, 0, 0};
    static const RDCU_MOUSE_REPORT move = {7, -5, 2, 0, 2, 0};
    static const RDCU_MOUSE_REPORT press = {0, 0, 0, 0, 4, 0};
    static const RDCU_MOUSE_REPORT origin = {65535, 0, -2, 0, 0, 1};
    struct pointer_axis x = {20, -100, 300, 0};
    struct pointer_axis y = {25, 10, 301, 0};
    int wheel = 0;

    reset_pointer_fixture();
    mouse_owner_event(&dos_vm);
    pointer_input(&tablet);
    check(mailbox.events == 0x11 && mailbox.x == 32768 && mailbox.y == 65535,
          "tablet writes both normalized words and sets exactly bit zero beside the press");
    pointer_input(&release);
    check(mailbox.events == 0x11 && mailbox.buttons == 0,
          "relative release preserves unread absolute position and press");
    check(pull_pointer(&x, &y, &wheel) == 1, "INT 33h takes a press after release");
    check(x.position == 100 && y.position == 301 && x.motion == 80 && y.motion == 276,
          "INT 33h scales both axes and applies absolute position after relative motion");
    check(mailbox.events == 0 && mailbox.dx == 0 && mailbox.dy == 0,
          "INT 33h consumes absolute flag and relative deltas");
    check(wheel == -3 && mailbox.wheel == 0, "INT 33h keeps signed wheel across device changes");

    pointer_input(&move);
    check(pull_pointer(&x, &y, &wheel) == 2 && x.position == 107 && y.position == 296,
          "relative movement resumes from the tablet position without replay");
    check(wheel == -1, "relative movement adds wheel after the tablet read");

    x.low = 200;
    x.high = 0;
    pointer_input(&press);
    pointer_input(&origin);
    check(pull_pointer(&x, &y, &wheel) == 4 && mailbox.events == 0,
          "new tablet report preserves a different unread relative press");
    check(x.position == 0 && y.position == 10,
          "reversed axis skips the tablet update and other axis reaches minimum");
    check(wheel == -3, "second tablet report adds wheel after relative movement");
}

static int take_mouse(RDCU_VMOUSE *mouse, RDCU_MOUSE_REPORT *report)
{
    struct mouse_client client = {0};

    client.status = 0x20;
    client.capture = report;
    return rdcu_vmouse_deliver(mouse, mouse->generation, &mouse_exec, &client);
}

static void test_bounded_pointer(void)
{
    RDCU_VMOUSE mouse = {0};
    RDCU_MOUSE_PRODUCER *source = &mouse.source;
    RDCU_MOUSE_REPORT event = {1, 0, 0, 0, 0, 0}, report = {0};
    unsigned i;
    int ordered = 1;

    resync_lines = resync_text_ok = 0;
    rdcu_vmouse_register(&mouse, 0x87, 0x1234);
    rdcu_mouse_report(source, &event, pointer_log);
    event.x = 0;
    for (i = 0; i < RDCU_MOUSE_TRANSITIONS; ++i) {
        event.buttons = (i & 1) ? 0 : 1;
        rdcu_mouse_report(source, &event, pointer_log);
    }
    event.x = 2;
    event.wheel = -1;
    for (i = 0; i < 128; ++i)
        rdcu_mouse_report(source, &event, pointer_log);
    check(source->count == RDCU_MOUSE_QUEUE_SIZE && !source->resynchronizations,
          "motion coalesces in a full transition queue");
    check(take_mouse(&mouse, &report) && report.buttons == 0 && report.x == 1,
          "leading motion keeps its state without consuming a transition");
    for (i = 0; i < RDCU_MOUSE_TRANSITIONS; ++i) {
        if (!take_mouse(&mouse, &report) || report.buttons != ((i & 1) ? 0 : 1) || report.x)
            ordered = 0;
        if (i < 2) {
            event.buttons = (i == 0) ? 2 : 0;
            event.x = event.wheel = 0;
            rdcu_mouse_report(source, &event, pointer_log);
        }
    }
    check(ordered && take_mouse(&mouse, &report) && report.buttons == 0 &&
          report.x == 256 && report.wheel == -128 &&
          take_mouse(&mouse, &report) && report.buttons == 2 &&
          take_mouse(&mouse, &report) && report.buttons == 0 &&
          !source->count && !source->resynchronizations,
          "full queue delivers every press and release in order across wrap");

    event.buttons = 1;
    rdcu_mouse_report(source, &event, pointer_log);
    check(take_mouse(&mouse, &report) && source->delivered == 1,
          "delivered press is recorded before overflow");
    for (i = 0; i < RDCU_MOUSE_TRANSITIONS; ++i) {
        event.buttons = i & 1;
        rdcu_mouse_report(source, &event, pointer_log);
    }
    event.buttons = 4;
    event.absolute = 1;
    event.x = 65535;
    event.y = 32000;
    rdcu_mouse_report(source, &event, pointer_log);
    check(source->count == 1 && source->delivered == 1 &&
          take_mouse(&mouse, &report) && report.buttons == 4 && report.absolute &&
          report.x == 65535 && report.y == 32000 && !source->count,
          "overflow resynchronizes directly to current net state");
    check(source->resynchronizations == 1 && resync_lines == 1 && resync_text_ok,
          "one overflow counts once and logs one line without input data");

    event.absolute = 0;
    event.x = 1;
    rdcu_mouse_report(source, &event, pointer_log);
    event.x = event.y = 0;
    for (i = 0; i < RDCU_MOUSE_TRANSITIONS; ++i) {
        event.buttons = (i & 1) ? 4 : 0;
        rdcu_mouse_report(source, &event, pointer_log);
    }
    event.buttons = 2;
    rdcu_mouse_report(source, &event, pointer_log);
    check(source->count == 1 && source->resynchronizations == 2 &&
          take_mouse(&mouse, &report) && report.buttons == 2 && !source->count,
          "overflow at seventeen occupied slots resynchronizes without wrapping over the head");

    event.buttons = 0;
    rdcu_mouse_report(source, &event, pointer_log);
    check(source->count && source->delivered == 2,
          "registration replacement starts with pending input and a delivered press");
    check(rdcu_mouse_pm_register(&mouse, 1, 1, 0x87, 0x1234) &&
          !source->count && source->delivered == 0 &&
          source->resynchronizations == 2,
          "reregistration clears queue and delivered buttons");
}

static void test_queued_absolute(void)
{
    RDCU_VMOUSE mouse = {0};
    RDCU_MOUSE_PRODUCER *source = &mouse.source;
    RDCU_MOUSE_REPORT event = {12, 7, -1, 0, 1, 0}, report = {0};

    rdcu_vmouse_register(&mouse, 0x87, 0x1234);
    rdcu_mouse_report(source, &event, pointer_log);
    event.absolute = 1;
    event.x = 21;
    event.y = 32;
    rdcu_mouse_report(source, &event, pointer_log);
    event.x = 65535;
    event.y = 60000;
    rdcu_mouse_report(source, &event, pointer_log);
    event.buttons = 0;
    event.x = 500;
    event.y = 1000;
    rdcu_mouse_report(source, &event, pointer_log);
    check(take_mouse(&mouse, &report) && report.buttons == 1 && !report.absolute &&
          report.x == 12 && report.y == 7 && report.wheel == -1 &&
          take_mouse(&mouse, &report) && report.buttons == 1 && report.absolute &&
          report.x == 65535 && report.y == 60000 && report.wheel == -2 &&
          take_mouse(&mouse, &report) && report.buttons == 0 && report.absolute &&
          report.x == 500 && report.y == 1000 && report.wheel == -1 &&
          !source->count,
          "each queued state keeps its own latest absolute position");

    event.buttons = 1;
    event.x = 17000;
    event.y = 23000;
    event.wheel = 0;
    rdcu_mouse_report(source, &event, pointer_log);
    event.buttons = 0;
    rdcu_mouse_report(source, &event, pointer_log);
    check(take_mouse(&mouse, &report) && report.buttons == 1 && report.absolute &&
          report.x == 17000 && report.y == 23000 &&
          take_mouse(&mouse, &report) && report.buttons == 0 && report.absolute &&
          report.x == 17000 && report.y == 23000 && !source->count,
          "absolute tap without hover presses and releases at the new position");
}

static void test_callback_limits(void)
{
    static const RDCU_MOUSE_REPORT edge = {40000, -40000, 40000, -40000, 1, 0};
    static const RDCU_MOUSE_REPORT motion = {-20000, 20000, -20000, 20000, 1, 0};
    RDCU_VMOUSE mouse = {0};
    RDCU_MOUSE_REPORT report = {0};
    RDCU_MOUSE_REGS regs;
    int taken;

    rdcu_vmouse_register(&mouse, 0x87, 0x1234);
    rdcu_mouse_report(&mouse.source, &edge, pointer_log);
    taken = take_mouse(&mouse, &report);
    rdcu_mouse_callback_regs(&report, 0, &regs);
    check(taken && regs.di == 0 && (s16)regs.ax == 32767 && (s16)regs.bx == -32768 &&
          (s16)regs.dx == 32767 && (s16)regs.si == -32768,
          "callback edge saturates all four signed words");

    rdcu_mouse_report(&mouse.source, &motion, pointer_log);
    rdcu_mouse_report(&mouse.source, &motion, pointer_log);
    taken = take_mouse(&mouse, &report);
    rdcu_mouse_callback_regs(&report, 1, &regs);
    check(taken && regs.di == 0 && (s16)regs.ax == -32768 && (s16)regs.bx == 32767 &&
          (s16)regs.dx == -32768 && (s16)regs.si == 32767,
          "coalesced callback motion saturates all four signed words");
}

static void test_mixed_pointer(void)
{
    static const RDCU_MOUSE_REPORT relative = {12, -7, -4, 3, 0, 0};
    static const RDCU_MOUSE_REPORT absolute = {65535, 32000, 1, -5, 0, 1};
    RDCU_VMOUSE mouse = {0};
    RDCU_MOUSE_REPORT first = {0}, second = {0};
    unsigned queued;
    int took_first, took_second;

    rdcu_vmouse_register(&mouse, 0x87, 0x1234);
    rdcu_mouse_report(&mouse.source, &relative, pointer_log);
    rdcu_mouse_report(&mouse.source, &absolute, pointer_log);
    queued = mouse.source.count;
    took_first = take_mouse(&mouse, &first);
    took_second = take_mouse(&mouse, &second);
    check(queued == 1 && took_first && !first.absolute && first.x == 12 && first.y == -7 &&
          took_second && second.absolute && second.x == 65535 && second.y == 32000 &&
          !mouse.source.count, "one entry delivers relative motion before absolute position");
    check(took_first && first.wheel == -3 && first.pan == -2 &&
          took_second && !second.wheel && !second.pan,
          "mixed callback entry delivers wheel and pan once");
}

static void test_mailbox_limits(void)
{
    RDCU_MOUSE_BLOCK resident = {0};
    RDCU_MOUSE_MAILBOX route = {0};
    RDCU_MOUSE_REPORT event = {0, 0, 100, 0, 0, 0};
    int wrote;

    rdcu_mouse_bind(&route, &resident, 1);
    rdcu_mouse_mail(&route, 1, 1, &event);
    wrote = rdcu_mouse_mail(&route, 1, 1, &event);
    check(wrote && resident.wheel == 127, "mailbox wheel saturates at positive 127");
    resident.wheel = 0;
    event.wheel = -100;
    rdcu_mouse_mail(&route, 1, 1, &event);
    wrote = rdcu_mouse_mail(&route, 1, 1, &event);
    check(wrote && resident.wheel == -127, "mailbox wheel saturates at negative 127");

    resident.sequence = 0xfe;
    event.wheel = 0;
    wrote = rdcu_mouse_mail(&route, 1, 1, &event);
    check(wrote && resident.sequence == 0xff, "mailbox sequence reaches FFh");
    wrote = rdcu_mouse_mail(&route, 1, 1, &event);
    check(wrote && !resident.sequence, "mailbox sequence wraps from FFh to 00h");
}

static void test_callback_reports(void)
{
    static const RDCU_MOUSE_REPORT motion = {3, -4, 0, 0, 0, 0};
    static const RDCU_MOUSE_REPORT incoming[] = {
        {9, 5, -2, 1, 0, 0}, {7, 0, 0, 0, 1, 0}
    };
    static const RDCU_MOUSE_REPORT press = {32000, 64000, 0, 0, 1, 1};
    RDCU_MOUSE_REPORT flood[RDCU_MOUSE_TRANSITIONS + 1] = {{0}};
    RDCU_MOUSE_PRODUCER *source = &mouse_callback.source;
    struct mouse_client client = {0};
    unsigned i, before;

    reset_pointer_fixture();
    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    pointer_input(&motion);
    client.incoming = incoming;
    client.incoming_count = sizeof(incoming) / sizeof(incoming[0]);
    check(rdcu_vmouse_deliver(&mouse_callback, mouse_callback.generation,
                              &mouse_exec, &client) && client.stable_report,
          "callback record stays stable when input arrives during delivery");
    system_vm_event(0);
    check(callback_calls == 3 && delivered_pointer[0].x == 3 &&
          delivered_pointer[1].x == 9 && delivered_pointer[1].y == 5 &&
          delivered_pointer[1].wheel == -2 && delivered_pointer[1].pan == 1 &&
          delivered_pointer[2].x == 7 && delivered_buttons[2] == 1 &&
          source->delivered == 1 && !source->count,
          "reports during delivery preserve later motion and the next transition");

    mouse_pm_entry(&system_vm, 1, 0x87, 0x1234);
    callback_calls = 0;
    before = source->resynchronizations;
    pointer_input(&press);
    for (i = 0; i < sizeof(flood) / sizeof(flood[0]); ++i)
        flood[i].buttons = i & 1;
    client.incoming = flood;
    client.incoming_count = sizeof(flood) / sizeof(flood[0]);
    check(rdcu_vmouse_deliver(&mouse_callback, mouse_callback.generation,
                              &mouse_exec, &client) && client.stable_report &&
          source->resynchronizations == before + 1 && source->delivered == 1 &&
          delivered_buttons[0] == 1 && delivered_pointer[0].absolute &&
          delivered_pointer[0].x == 32000 && delivered_pointer[0].y == 64000,
          "overflow during delivery preserves the in-flight absolute press");
    system_vm_event(0);
    check(callback_calls == 2 && delivered_buttons[1] == 0x0100 &&
          !source->delivered && !source->count,
          "overflow during delivery still releases the button");

    callback_calls = 0;
    client.replacement = &motion;
    pointer_input(&press);
    check(rdcu_vmouse_deliver(&mouse_callback, mouse_callback.generation,
                              &mouse_exec, &client) &&
          !source->delivered && source->count == 1 && callback_pending,
          "completion cannot change the replacement registration's buttons");
    system_vm_event(0);
    check(callback_calls == 2 && delivered_pointer[1].x == 3 &&
          !source->count && !callback_pending,
          "replacement posted during unwind delivers after the old callback");
}

/* Question 149 fixes the execution context. The fixture is handed that
   context by the caller and leaves the scheduling mechanism open. */
static int dos_handler_context(const struct vm *registered_vm,
                               const struct vm *executing_vm, int registration_live)
{
    return registration_live && registered_vm == &dos_vm &&
           registered_vm == executing_vm;
}

static void test_dos_handler_context(void)
{
    struct vm other_vm = {0};

    check(dos_handler_context(&dos_vm, &dos_vm, 1) &&
          !dos_handler_context(&dos_vm, &other_vm, 1) &&
          !dos_handler_context(&dos_vm, &system_vm, 1) &&
          !dos_handler_context(&dos_vm, &dos_vm, 0),
          "INT 33h function 0Ch handler requires its own live DOS VM");
}

static void test_int33_widths(void)
{
    struct pointer_axis x = {30000, 0, 32767, 0};
    struct pointer_axis y = {0, 0, 32767, 0};
    int wheel = 0;

    reset_pointer_fixture();
    mailbox.dx = 32000;
    mailbox.wheel = 100;
    pull_pointer(&x, &y, &wheel);
    check(x.position == 0, "INT 33h wraps CX before clamping a relative position");
    mailbox.wheel = 100;
    pull_pointer(&x, &y, &wheel);
    check((u8)wheel == 0xc8 && wheel == -56, "INT 33h wraps unread wheel in a byte");
    x.position = y.position = 0;
    x.low = y.low = 100;
    x.high = y.high = 50;
    mailbox.dx = mailbox.dy = 20;
    pull_pointer(&x, &y, &wheel);
    check(x.position == 50 && y.position == 50,
          "INT 33h applies both relative clamps on both axes with reversed limits");
}

static void test_mailbox_lifetime(void)
{
    RDCU_MOUSE_BLOCK resident = {0};
    struct mouse_offer offer = {0};
    RDCU_MOUSE_REPORT event = {9, -3, 2, 0, 24, 0};
    static const RDCU_MOUSE_REPORT tablet = {123, 456, -1, 0, 1, 1};
    static const RDCU_MOUSE_REPORT next = {5, 7, 3, 0, 0, 0};

    u32 base = (u32)&resident - 0x20000UL;

    rdcu_mouse_offer_prepare(&offer, 0x2000, 0, 15, OFFER_LINEAR, OFFER_SIZE, base, 9, RDHO_LOW, RDHO_HIGH);
    rdcu_mouse_offer_run(&offer);
    check(offer.phase == OFFER_PENDING && !rdcu_mouse_mail(&offer.route, 9, 1, &event) && !resident.sequence,
          "rejected mouse offer never opens the mailbox");
    rdcu_mouse_offer_prepare(&offer, 0x2000, 0, 16, OFFER_LINEAR, OFFER_SIZE, base, 9, RDHO_LOW, RDHO_HIGH);
    check(offer.phase == OFFER_PREPARED && !rdcu_mouse_mail(&offer.route, 9, 1, &event),
          "Prepared validates without writing the mailbox");
    rdcu_mouse_offer_run(&offer);
    check(!rdcu_mouse_mail(&offer.route, 8, 1, &event) &&
          !rdcu_mouse_mail(&offer.route, 9, 0, &event) && !resident.sequence,
          "mailbox requires the current generation and a DOS owner");
    check(offer.phase == OFFER_RUNNING && rdcu_mouse_mail(&offer.route, 9, 1, &event) && resident.sequence == 1 &&
          resident.buttons == 24 && resident.events == 6,
          "DOS owner publishes fourth and fifth presses in layout 1");
    rdcu_mouse_mail(&offer.route, 9, 1, &tablet);
    resident.flags = 0x1234;
    resident.wheel_control = 0x5678;
    rdcu_mouse_offer_revoke(&offer);
    check(offer.phase == OFFER_PENDING && !offer.resident && !offer.generation,
          "revocation retires the validated offer");
    rdcu_mouse_offer_run(&offer);
    check(!offer.route.block, "revocation clears the mailbox pointer");
    check(!offer.route.generation, "revocation clears the mailbox generation");
    check(!rdcu_mouse_mail(&offer.route, 9, 1, &event) && resident.sequence == 2,
          "revocation closes the mailbox before DOS resumes");
    check(!resident.dx && !resident.dy && !resident.wheel && !resident.buttons &&
          !resident.events && !resident.x && !resident.y &&
          resident.flags == 0x1234 && resident.wheel_control == 0x5678,
          "revocation drops unread producer state and preserves DOS controls");

    /* The resident DOS producer can write between offers. */
    resident.dx = 9;
    resident.dy = -3;
    resident.wheel = 2;
    resident.buttons = 1;
    resident.events = 0x11;
    resident.x = 123;
    resident.y = 456;
    ++resident.sequence;
    rdcu_mouse_offer_prepare(&offer, 0x2000, 0, 16, OFFER_LINEAR, OFFER_SIZE, base, 10, RDHO_LOW, RDHO_HIGH);
    rdcu_mouse_offer_run(&offer);
    check(!rdcu_mouse_mail(&offer.route, 9, 1, &event) && resident.sequence == 3 &&
          rdcu_mouse_mail(&offer.route, 10, 1, &next) && resident.sequence == 4,
          "new offer at the same address rejects the old generation");
    check(resident.dx == 5 && resident.dy == 7 && resident.wheel == 3 &&
          !resident.buttons && !resident.events && !resident.x && !resident.y &&
          resident.flags == 0x1234 && resident.wheel_control == 0x5678,
          "same-address bind starts with only the new producer input");
}

/* Fake INT 2Fh discovery presents the Phase 7 DDB's PM entry. */
static int discover_pm_entry(u16 ax, u16 bx, u16 *es, u16 *di)
{
    return rdcu_mouse_discover(ax, bx, DDB_DEVICE, DDB_PM ? 0x97 : 0, 0x4321, es, di);
}

static void test_mouse_abi(void)
{
    RDCU_VMOUSE cb = {0};
    RDCU_MOUSE_REGS regs;
    RDCU_MOUSE_REPORT event = {-5, 7, -129, 131, 17, 0};
    u16 es = 0, di = 0;

    check(!discover_pm_entry(0x1684, 0x3D34, &es, &di) &&
          !discover_pm_entry(0x1600, 0x6D40, &es, &di) && !es && !di &&
          discover_pm_entry(0x1684, 0x6D40, &es, &di) && es == 0x97 && di == 0x4321,
          "INT 2Fh 1684h discovers only the RDC DDB PM entry");
    check(!rdcu_mouse_pm_register(&cb, 0, 1, 0x87, 0x3456) &&
          !rdcu_mouse_pm_register(&cb, 1, 0, 0x87, 0x3456) &&
          !rdcu_mouse_pm_register(&cb, 1, 1, 0, 0x3456) && !cb.generation,
          "PM entry gates function 1 on System VM and a callback selector");
    check(rdcu_mouse_pm_register(&cb, 1, 1, 0x87, 0x3456) &&
          cb.selector == 0x87 && cb.offset == 0x3456,
          "PM entry registers the CX selector and DX offset");
    rdcu_mouse_callback_regs(&event, 2, &regs);
    check((s16)regs.ax == -5 && regs.bx == 7 && regs.cx == 0x0211 &&
          (s16)regs.dx == -129 && regs.si == 131 && regs.di == 0,
          "callback packs relative words and old and new button bytes");
    event.absolute = 1;
    event.x = 65535;
    event.y = 32768;
    rdcu_mouse_callback_regs(&event, 17, &regs);
    check(regs.ax == 65535 && regs.bx == 32768 && regs.di == 1,
          "callback packs unsigned tablet words and DI one");
}

/* A named case starts at its scenario's setup. Earlier observations in that
   scenario can drive state transitions, but only the selected one is scored. */
#define RUN_SCENARIO(test) \
    do { if (!scenario || strcmp(scenario, #test) == 0) test(); } while (0)

int main(int argc, char **argv)
{
    const char *scenario = NULL;

    if (argc == 3) {
        scenario = argv[1];
        selected_case = argv[2];
    } else if (argc != 1)
        return 2;
    RUN_SCENARIO(test_keys);
    RUN_SCENARIO(test_hotkeys);
    RUN_SCENARIO(test_system_keys);
    RUN_SCENARIO(test_leds);
    RUN_SCENARIO(test_callback_execution);
    RUN_SCENARIO(test_nested_callback);
    RUN_SCENARIO(test_callback_disable);
    RUN_SCENARIO(test_system_vm_teardown);
    RUN_SCENARIO(test_mouse_ownership);
    RUN_SCENARIO(test_release_pm_retry);
    RUN_SCENARIO(test_release_during_callback);
    RUN_SCENARIO(test_release_event_rollover);
    RUN_SCENARIO(test_delivery_budget);
    RUN_SCENARIO(test_release_fences);
    RUN_SCENARIO(test_mouse_pm_caller);
    RUN_SCENARIO(test_posted_generation);
    RUN_SCENARIO(test_retire_in_call);
    RUN_SCENARIO(test_int33_widths);
    RUN_SCENARIO(test_mouse_interrupt);
    RUN_SCENARIO(test_pointer);
    RUN_SCENARIO(test_mouse_offer);
    RUN_SCENARIO(test_bounded_pointer);
    RUN_SCENARIO(test_queued_absolute);
    RUN_SCENARIO(test_callback_reports);
    RUN_SCENARIO(test_absolute_route);
    RUN_SCENARIO(test_mailbox_lifetime);
    RUN_SCENARIO(test_mouse_abi);
    RUN_SCENARIO(test_key_breaks);
    RUN_SCENARIO(test_shared_key);
    RUN_SCENARIO(test_shared_source);
    RUN_SCENARIO(test_hid_detach_source);
    RUN_SCENARIO(test_repeat_eviction);
    RUN_SCENARIO(test_callback_limits);
    RUN_SCENARIO(test_mixed_pointer);
    RUN_SCENARIO(test_mailbox_limits);
    RUN_SCENARIO(test_dos_handler_context);
    if (selected_case) {
        fprintf(stderr, "Unknown case: %s\n", selected_case);
        return 2;
    }
    printf("enhkbmodel: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
