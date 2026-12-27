/* Host model of the live input host, design record 0010, sections 7, 8.2,
   20.8 and 22.10: HID reports through the key translator and the pointer
   path to fake VKD, VMD and VMM services. */
#ifndef RDCU_TEST_ENH_INPUT
#error RDCU_TEST_ENH_INPUT is required for this host model
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcukey.h"
#include "rdcuvinp.h"
#include "rdcuspd.h"
#include "rdcuhdsg.h"

#define VM_CREATING 0x04
#define VM_NOT_EXECUTABLE 0x10
#define VM_PM_EXEC 0x20
#define SHIFT_BYTE 0x417

/* A fake VM control block: CB_VM_Status, CB_High_Linear, then the memory. */
struct vm {
    u32 control[2];
    u8 low_memory[SHIFT_BYTE + 1];
};

static struct vm system_vm, dos_vm;
static struct vm *kbd_focus, *mouse_focus;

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
        printf("enhinlive: %u checks, %u failures\n", checks, failures);
        exit(failures != 0);
    }
}

/* ---- fake services ---- */

static int in_input_event, in_mouse_event, in_tick;
static unsigned force_calls, force_outside, force_room = 64;
static u32 forced_focus;
static u8 forced[128];
static unsigned forced_count;
static unsigned global_requests, global_cancels, refuse_global;
static u32 global_handle, cancelled_global;
static unsigned priority_posts, priority_cancels, refuse_priority;
static u32 posted_refs[16], posted_vms[16], cancelled_handles[16];
static u32 next_handle = 100;
static unsigned led_sets, led_set_outside;
static u32 led_value;
static unsigned log_lines;

static u32 fake_sys_vm(void)
{
    return (u32)&system_vm;
}

static u32 fake_kbd_owner(void)
{
    return (u32)kbd_focus;
}

static u32 fake_mouse_owner(void)
{
    return (u32)mouse_focus;
}

static u32 fake_vm_status(u32 vm)
{
    return rdcu_vinput_cb_status(((struct vm *)vm)->control);
}

static const u8 *fake_vm_memory(u32 vm)
{
    return rdcu_vinput_cb_memory(((struct vm *)vm)->control);
}

static unsigned fake_force(u32 focus, const u8 *bytes, unsigned count)
{
    unsigned taken = count < force_room ? count : force_room;

    ++force_calls;
    force_outside += !in_input_event;
    forced_focus = focus;
    if (taken <= sizeof(forced) - forced_count) {
        memcpy(forced + forced_count, bytes, taken);
        forced_count += taken;
    }
    force_room -= taken;
    return taken < count ? count : 0;       /* as VKD_Force_Keys, which restores ECX */
}

static u32 fake_global_event(void)
{
    ++global_requests;
    if (refuse_global)
        return 0;
    global_handle = next_handle++;
    return global_handle;
}

static void fake_cancel_global(u32 handle)
{
    ++global_cancels;
    cancelled_global = handle;
}

static u32 fake_priority_event(u32 vm, u32 reference)
{
    if (priority_posts < 16) {
        posted_refs[priority_posts] = reference;
        posted_vms[priority_posts] = vm;
    }
    ++priority_posts;
    return refuse_priority ? 0 : next_handle++;
}

static void fake_cancel_priority(u32 handle)
{
    if (priority_cancels < 16)
        cancelled_handles[priority_cancels] = handle;
    ++priority_cancels;
}

static void fake_set_leds(u32 indicators)
{
    ++led_sets;
    led_set_outside += !in_tick;
    led_value = indicators;
}

static void fake_log(const char *line)
{
    (void)line;
    ++log_lines;
}

static int published_running;
static unsigned offer_runs;
static int offer_open;

static int fake_offer_running(void)
{
    return published_running;
}

/* As rdcu_mouse_offer_run with the PM entry: Running and admission open. */
static void fake_run_offer(RDCU_MOUSE_OFFER *offer)
{
    ++offer_runs;
    offer->phase = OFFER_RUNNING;
    offer_open = 1;
}

/* The System VM's client during a callback. */
struct client {
    int pm;
    unsigned saves, restores, begins, ends, to_pm, to_v86, calls;
    char order[16];
    unsigned steps;
    u16 selector, offset;
    RDCU_MOUSE_REPORT report, first;
    u8 previous;
    void (*during)(void);
};

static void step(struct client *c, char what)
{
    if (c->steps < sizeof(c->order) - 1)
        c->order[c->steps++] = what;
}

static void ex_save(void *p) { struct client *c = p; ++c->saves; step(c, 's'); }
static u32 ex_status(void *p) { return ((struct client *)p)->pm ? VM_PM_EXEC : 0; }
static void ex_pm(void *p) { struct client *c = p; ++c->to_pm; c->pm = 1; step(c, 'p'); }
static void ex_begin(void *p) { struct client *c = p; ++c->begins; step(c, 'b'); }
static void ex_end(void *p) { struct client *c = p; ++c->ends; step(c, 'e'); }
static void ex_v86(void *p) { struct client *c = p; ++c->to_v86; c->pm = 0; step(c, 'v'); }
static void ex_restore(void *p) { struct client *c = p; ++c->restores; step(c, 'r'); }

static void ex_call(void *p, u16 selector, u16 offset, const RDCU_MOUSE_REPORT *report,
                    u8 previous)
{
    struct client *c = p;

    ++c->calls;
    step(c, 'c');
    c->selector = selector;
    c->offset = offset;
    c->report = *report;
    if (c->calls == 1)
        c->first = *report;
    c->previous = previous;
    if (c->during)
        c->during();
}

static const RDCU_VMOUSE_EXEC exec = {
    ex_save, ex_status, ex_pm, ex_begin, ex_call, ex_end, ex_v86, ex_restore
};

static const RDCU_VINPUT_OPS ops = {
    fake_sys_vm, fake_kbd_owner, fake_mouse_owner, fake_vm_status, fake_vm_memory,
    fake_force, fake_global_event, fake_cancel_global, fake_priority_event,
    fake_cancel_priority, fake_set_leds, fake_log, fake_offer_running, fake_run_offer, &exec
};

static RDCU_VINPUT input;
static RDCU_VMOUSE mouse;
static RDCU_MOUSE_OFFER offer;
static RDCU_MOUSE_BLOCK resident;

static void setup(int admit)
{
    memset(&system_vm, 0, sizeof(system_vm));
    memset(&dos_vm, 0, sizeof(dos_vm));
    system_vm.control[1] = (u32)system_vm.low_memory;
    dos_vm.control[1] = (u32)dos_vm.low_memory;
    kbd_focus = mouse_focus = &system_vm;
    memset(&mouse, 0, sizeof(mouse));
    memset(&offer, 0, sizeof(offer));
    memset(&resident, 0, sizeof(resident));
    offer.phase = OFFER_RUNNING;
    offer.resident = &resident;
    offer.generation = 7;
    rdcu_mouse_bind(&offer.route, &resident, 7);
    offer_open = 1;
    published_running = 1;
    offer_runs = 0;
    in_input_event = in_mouse_event = in_tick = 0;
    force_calls = force_outside = forced_count = 0;
    force_room = 64;
    forced_focus = 0;
    global_requests = global_cancels = refuse_global = 0;
    global_handle = cancelled_global = 0;
    priority_posts = priority_cancels = refuse_priority = 0;
    led_sets = led_set_outside = 0;
    led_value = 0;
    log_lines = 0;
    rdcu_vinput_init(&input, &ops, &mouse, &offer, &offer_open);
    if (admit) {
        rdcu_vinput_admit(&input);
        input.led_ticks = input.led_countdown = 3;      /* a short light period */
    }
    /* RDCUMOUS.DRV's registration through the PM entry, function 1. */
    rdcu_mouse_pm_register(&mouse, 1, 1, 0x1234, 0x0567);
}

static void input_event(void)
{
    in_input_event = 1;
    rdcu_vinput_event(&input);
    in_input_event = 0;
}

static void tick(void)
{
    in_tick = 1;
    rdcu_vinput_tick(&input);
    in_tick = 0;
}

static void mouse_event(u32 reference, struct client *c)
{
    in_mouse_event = 1;
    rdcu_vinput_mouse_event(&input, reference, c);
    in_mouse_event = 0;
}

static void key(unsigned source, u32 usage, int brk)
{
    rdcu_key_event(source, usage, brk);
}

static void pointer(u32 flags, int wheel, int absolute, long x, long y)
{
    USB_MOUSE_EVENT event;

    memset(&event, 0, sizeof(event));
    event.ButtonFlags = (USHORT)flags;
    event.Wheel = (SHORT)wheel;
    event.Absolute = (UCHAR)absolute;
    event.X = x;
    event.Y = y;
    OsMouseInput(&event);
}

/* ---- scenarios ---- */

static void test_gate(void)
{
    setup(0);
    check(!rdcu_vinput_live(&input), "delivery is closed before the offer runs");
    key(0, 0x04, 0);
    pointer(UMOU_LEFT_DOWN, 0, 0, 3, 4);
    tick();
    input_event();
    check(!global_requests && !priority_posts && !force_calls && !input.keys.queued,
          "closed delivery queues and schedules nothing");
    rdcu_vinput_admit(&input);
    check(rdcu_vinput_live(&input) && input.led_ticks == RDCU_VINPUT_LED_TICKS,
          "the running offer opens delivery");
    offer_open = 0;
    key(0, 0x04, 0);
    check(!rdcu_vinput_live(&input) && !global_requests, "closed PM admission closes delivery");
    offer_open = 1;
    offer.phase = OFFER_PREPARED;
    pointer(UMOU_LEFT_DOWN, 0, 0, 3, 4);
    check(!rdcu_vinput_live(&input) && !priority_posts, "Prepared offer keeps delivery closed");
}

static void test_advance(void)
{
    setup(1);
    offer.phase = OFFER_PREPARED;
    offer_open = 0;
    published_running = 0;
    rdcu_vinput_advance(&input);
    key(0, 0x04, 0);
    check(!offer_runs && offer.phase == OFFER_PREPARED && !global_requests,
          "Prepared offer waits for the published Running phase");
    published_running = 1;
    rdcu_vinput_advance(&input);
    check(offer_runs == 1 && offer.phase == OFFER_RUNNING && rdcu_vinput_live(&input),
          "published Running moves the offer to Running and opens delivery");
    rdcu_vinput_advance(&input);
    key(0, 0x04, 0);
    check(offer_runs == 1 && global_requests == 1, "Running is entered once and keys flow");
    offer.phase = OFFER_PENDING;
    rdcu_vinput_advance(&input);
    check(offer_runs == 1, "a revoked offer is not run again");
}

static void test_key_route(void)
{
    static const u8 make_a[] = { 0x1E }, both_a[] = { 0x1E, 0x9E };

    setup(1);
    key(0, 0x04, 0);
    check(global_requests == 1 && !force_calls, "a key asks for the input event and waits for it");
    key(0, 0x04, 1);
    check(global_requests == 1, "one input event serves queued keys");
    input_event();
    check(force_calls == 2 && !force_outside && forced_focus == (u32)&system_vm &&
          forced_count == 2 && !memcmp(forced, both_a, 2),
          "input event forces the set-1 make and break into the focus VM");
    check(!input.keys.queued && !input.event_handle, "accepted keys leave the queue");
    setup(1);
    force_room = 0;
    key(1, 0x04, 0);
    input_event();
    check(input.keys.queued == 1 && force_calls == 1, "VKD full retains the key");
    tick();
    check(global_requests == 2, "the tick asks again for a retained key");
    force_room = 64;
    input_event();
    check(forced_count == 1 && !memcmp(forced, make_a, 1) && !input.keys.queued,
          "retry forces only the unaccepted suffix");
}

static void test_focus(void)
{
    setup(1);
    kbd_focus = &dos_vm;
    dos_vm.control[0] = VM_CREATING;
    key(0, 0x05, 0);
    input_event();
    check(!force_calls && input.keys.queued == 1, "key held while the focus VM is created");
    dos_vm.control[0] = VM_NOT_EXECUTABLE;
    input_event();
    check(!force_calls, "key held while the focus VM cannot run");
    dos_vm.control[0] = 0;
    input_event();
    check(force_calls == 1 && forced_focus == (u32)&dos_vm && forced[0] == 0x30,
          "key reaches the DOS session with the focus");
    kbd_focus = NULL;
    key(0, 0x05, 1);
    input_event();
    check(force_calls == 1 && input.keys.queued == 1, "no focus VM holds the key");
    kbd_focus = &system_vm;
    input_event();
    check(force_calls == 2 && forced_focus == (u32)&system_vm && forced[1] == 0xB0,
          "focus change sends the break to the new focus");
}

static void test_leds(void)
{
    setup(1);
    kbd_focus = &dos_vm;
    dos_vm.low_memory[SHIFT_BYTE] = 0x40;          /* Caps Lock */
    tick();
    tick();
    check(!global_requests, "lights are read on the measured period only");
    tick();
    check(global_requests == 1, "the light period asks for the input event");
    input_event();
    check(!led_sets, "the input event never calls into the HID class");
    tick();
    check(led_sets == 1 && !led_set_outside && led_value == ULED_CAPS,
          "the next tick gives Caps Lock to the keyboards");
    dos_vm.low_memory[SHIFT_BYTE] = 0x7F;          /* every lock and shift bit */
    tick(); tick(); tick();
    input_event();
    tick();
    check(led_sets == 2 && led_value == (ULED_CAPS | ULED_NUM | ULED_SCROLL),
          "all three lock lights map to the NT indicator bits");
    tick(); tick();
    input_event();
    tick();
    check(led_sets == 2, "unchanged lock state sends nothing");
    dos_vm.control[0] = VM_NOT_EXECUTABLE;
    dos_vm.low_memory[SHIFT_BYTE] = 0;
    input_event();
    tick(); tick(); tick();
    input_event();
    tick();
    check(led_sets == 2, "a blocked focus VM's shift byte is not read");
}

static void test_pointer_route(void)
{
    struct client c;

    setup(1);
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    pointer(UMOU_LEFT_DOWN, 0, 0, 5, -6);
    check(priority_posts == 1 && posted_vms[0] == (u32)&system_vm && posted_refs[0] == mouse.post.id,
          "Windows-owned report posts one System VM event by its ID");
    pointer(0, 0, 0, 1, 1);
    check(priority_posts == 1, "a second report waits for the posted event");
    mouse_event(posted_refs[0], &c);
    check(c.calls >= 1 && c.selector == 0x1234 && c.offset == 0x0567 && c.first.buttons == 1 &&
          c.first.x == 5 && c.first.y == -6 && !c.first.absolute,
          "callback receives the press with its motion at the registered address");
    check(!strncmp(c.order, "sbcer", 5), "PM callback nests without a mode change");
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    pointer(UMOU_LEFT_UP, 0, 0, 0, 0);
    mouse_event(posted_refs[1], &c);
    check(priority_posts == 2 && c.calls == 1 && c.first.buttons == 0 && c.previous == 1,
          "release clears the button after the delivered press");
    setup(1);
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    pointer(UMOU_WHEEL, 3, 0, 0, 0);
    mouse_event(posted_refs[0], &c);
    check(c.calls == 1 && c.report.wheel == 3, "wheel detents reach the callback");
    setup(1);
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    pointer(0, 3, 0, 1, 0);
    mouse_event(posted_refs[0], &c);
    check(c.calls == 1 && c.report.wheel == 0, "wheel counts only with the wheel flag");
    setup(1);
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    pointer(UMOU_RIGHT_DOWN | UMOU_B5_DOWN, 0, 1, 40000, 20000);
    mouse_event(posted_refs[0], &c);
    check(c.calls == 1 && c.report.absolute && c.report.buttons == 0x12 &&
          (u16)c.report.x == 40000 && (u16)c.report.y == 20000,
          "tablet position and buttons two and five reach the callback");
}

/* /SPEED:n: the DOS driver's own scaling, its remainders carried; a tablet's
   position is not scaled. */
static void test_pointer_speed(void)
{
    struct client c;
    long sum = 0;
    int i;

    setup(1);
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    rdcu_mspeed = 100;
    pointer(0, 0, 0, 5, -6);
    mouse_event(posted_refs[0], &c);
    check(c.calls == 1 && c.first.x == 10 && c.first.y == -12, "200 percent doubles the motion");
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    pointer(0, 0, 1, 40000, 20000);
    mouse_event(posted_refs[1], &c);
    check(c.calls == 1 && (u16)c.report.x == 40000 && (u16)c.report.y == 20000,
          "a tablet position is not scaled");
    setup(1);
    rdcu_mspeed = 200;
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    pointer(0, 0, 0, 6000000L, 0);
    mouse_event(posted_refs[0], &c);
    check(c.calls && c.first.x > 0, "a huge motion keeps its direction");
    setup(1);
    rdcu_mspeed = 25;
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    pointer(0, 0, 0, -32768L, 0);
    mouse_event(posted_refs[0], &c);
    check(c.calls && c.first.x == -16384, "the largest 16-bit motion is halved whole");
    setup(1);
    for (i = 0; i < 4; ++i) {
        memset(&c, 0, sizeof(c));
        c.pm = 1;
        pointer(0, 0, 0, 1, 0);
        if (priority_posts) {
            mouse_event(posted_refs[priority_posts - 1], &c);
            sum += c.calls ? c.first.x : 0;
            priority_posts = 0;
        }
    }
    check(sum == 2, "50 percent keeps the remainder of slow motion");
    rdcu_mspeed = 0;
}

static void test_v86_entry(void)
{
    struct client c;

    setup(1);
    memset(&c, 0, sizeof(c));
    pointer(UMOU_MIDDLE_DOWN, 0, 0, 0, 0);
    mouse_event(posted_refs[0], &c);
    check(c.calls == 1 && !strcmp(c.order, "spbcevr") && !c.pm,
          "V86 entry switches to PM before nesting and restores V86 before the frame");
}

static void test_dos_owner(void)
{
    setup(1);
    mouse_focus = &dos_vm;
    pointer(UMOU_LEFT_DOWN, 2, 0, 7, 8);
    pointer(UMOU_WHEEL, -1, 0, 1, 1);
    check(!priority_posts && resident.dx == 8 && resident.dy == 9 && resident.wheel == -1 &&
          (resident.buttons & 1) && (resident.events & 0x10),
          "DOS-owned reports accumulate in the mailbox without a callback");
    mouse_focus = NULL;
    pointer(0, 0, 0, 5, 5);
    check(!priority_posts && resident.dx == 0 && resident.dy == 0,
          "no owner leaves the mailbox cleared and posts nothing");
}

static void test_owner_change(void)
{
    struct client c;
    u32 first;

    setup(1);
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    pointer(UMOU_LEFT_DOWN, 0, 0, 0, 0);
    first = posted_refs[0];
    mouse_event(first, &c);
    check(c.calls == 1 && mouse.source.delivered == 1, "Windows holds the left button");
    mouse_focus = &dos_vm;
    pointer(0, 0, 0, 1, 0);
    check(priority_posts == 2 && posted_refs[1] != first && posted_vms[1] == (u32)&system_vm,
          "leaving Windows posts the release");
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    mouse_event(first, &c);
    check(!c.calls, "the delivered event's ID cannot run again");
    mouse_event(posted_refs[1], &c);
    check(c.calls == 1 && c.report.buttons == 0 && !mouse.source.delivered,
          "the release reaches Windows before DOS reads the pointer");
}

static void test_post_retry(void)
{
    struct client c;

    setup(1);
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    refuse_priority = 1;
    pointer(UMOU_LEFT_DOWN, 0, 0, 0, 0);
    check(priority_posts == 1 && !mouse.pending && mouse.waiting_for_pm,
          "an unscheduled event waits for an eligibility signal");
    refuse_priority = 0;
    pointer(0, 0, 0, 1, 1);
    check(priority_posts == 1, "new reports do not repost while waiting");
    tick();
    check(global_requests == 1, "the tick asks for the eligibility signal");
    input_event();
    check(priority_posts == 2 && mouse.pending, "the input event reposts the waiting delivery");
    mouse_event(posted_refs[1], &c);
    check(c.calls >= 1 && c.first.buttons == 1, "the retried event delivers the press");
}

static void test_slot_reuse(void)
{
    struct client c;
    unsigned i;

    setup(1);
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    pointer(UMOU_LEFT_DOWN, 0, 0, 0, 0);
    mouse_event(posted_refs[0], &c);
    /* Each change of owner with the button held posts a release or a report. */
    for (i = 0; i < 5; ++i) {
        mouse_focus = (i & 1) ? &system_vm : &dos_vm;
        pointer(0, 0, 0, 1, 0);
    }
    /* IDs 2 to 6 are unentered; 6 reuses the slot of 2 and is current. */
    check(priority_posts == 6 && priority_cancels == 1 && cancelled_handles[0],
          "a reused slot cancels its older unentered event");
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    mouse_event(posted_refs[1], &c);
    check(!c.calls, "an event whose slot was reused is rejected by its ID");
    mouse_event(0, &c);
    check(!c.calls, "reference zero is never an event");
}

static void test_close(void)
{
    struct client c;
    u32 entered;

    setup(1);
    key(0, 0x04, 0);
    pointer(UMOU_LEFT_DOWN, 0, 0, 0, 0);
    entered = posted_refs[0];
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    mouse_event(entered, &c);
    pointer(UMOU_LEFT_UP, 0, 0, 0, 0);
    rdcu_vinput_close(&input);
    rdcu_mouse_teardown(&mouse);
    check(global_cancels == 1 && cancelled_global == global_handle,
          "close cancels the pending input event");
    check(priority_cancels == 1, "close cancels only the unentered priority event");
    check(!input.keys.queued && !rdcu_vinput_live(&input), "close drops queued keys and closes delivery");
    memset(&c, 0, sizeof(c));
    c.pm = 1;
    mouse_event(posted_refs[1], &c);
    key(0, 0x04, 0);
    input_event();
    check(!c.calls && !force_calls && global_requests == 1, "nothing is delivered after close");
}

static void test_client_regs(void)
{
    u32 client[RDCU_CLIENT_DWORDS];
    RDCU_MOUSE_REPORT r;
    unsigned i;

    setup(1);
    for (i = 0; i < RDCU_CLIENT_DWORDS; ++i)
        client[i] = 0xA5A50000UL | i;
    memset(&r, 0, sizeof(r));
    r.x = -2; r.y = 3; r.buttons = 5; r.wheel = -1; r.pan = 2; r.absolute = 1;
    rdcu_vinput_client_regs(client, &r, 4);
    check(client[7] == 0xA5A5FFFEUL && client[4] == 0xA5A50003UL &&
          client[6] == 0xA5A50405UL && client[5] == 0xA5A5FFFFUL &&
          client[1] == 0xA5A50002UL && client[0] == 0xA5A50001UL,
          "callback registers fill the client low words and keep the high words");
    check(client[2] == 0xA5A50002UL && client[3] == 0xA5A50003UL && client[8] == 0xA5A50008UL,
          "other client dwords are untouched");
    check(rdcu_vinput_cb_status(system_vm.control) == system_vm.control[0] &&
          rdcu_vinput_cb_memory(dos_vm.control) == dos_vm.low_memory,
          "control block status and memory come from dwords zero and one");
}

static void test_key_chain(void)
{
    static const u8 ctrl_alt_del[] = { 0x1D, 0x38, 0xE0, 0x53 };

    setup(1);
    key(0, 0xE0, 0);
    key(1, 0xE2, 0);
    key(0, 0x4C, 0);
    input_event();
    check(forced_count == 4 && !memcmp(forced, ctrl_alt_del, 4),
          "keys from two keyboards reach VKD as one set-1 sequence in order");
}

static void test_key_sources(void)
{
    setup(1);
    key(0, 0x04, 0);
    key(1, 0x04, 0);
    input_event();
    check(forced_count == 1 && forced[0] == 0x1E, "two keyboards holding A give one make");
    key(0, 0x04, 1);
    input_event();
    check(forced_count == 1, "a key held on a second keyboard keeps its make until both release");
    key(1, 0x04, 1);
    input_event();
    check(forced_count == 2 && forced[1] == 0x9E, "the last release gives the break");
}

#define RUN(test) \
    do { if (!scenario || strcmp(scenario, #test) == 0) test(); } while (0)

int main(int argc, char **argv)
{
    const char *scenario = NULL;

    if (argc > 1)
        scenario = argv[1];
    if (argc > 2)
        selected_case = argv[2];
    RUN(test_gate);
    RUN(test_advance);
    RUN(test_key_route);
    RUN(test_focus);
    RUN(test_leds);
    RUN(test_pointer_route);
    RUN(test_pointer_speed);
    RUN(test_v86_entry);
    RUN(test_dos_owner);
    RUN(test_owner_change);
    RUN(test_post_retry);
    RUN(test_slot_reuse);
    RUN(test_close);
    RUN(test_client_regs);
    RUN(test_key_chain);
    RUN(test_key_sources);
    if (selected_case) {
        fprintf(stderr, "no case %s in %s\n", selected_case, scenario ? scenario : "all");
        return 2;
    }
    printf("enhinlive: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
