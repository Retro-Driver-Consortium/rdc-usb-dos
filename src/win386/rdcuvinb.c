/* The live input host's VMM, VKD and VMD bindings (design record 0010, sections 8.2,
   20.8 and 22.10). */
#include "rdcuvinp.h"
#include "rdcuhdsg.h"
#include "rdcvlib.h"
#ifdef RDCU_TEST_HOLD
#include "rdcuvprb.h"
#endif

#ifndef RDCU_POLL_CLASSES
#error The input bindings belong to an image with the class drivers.
#endif

extern u32 __cdecl rdcu_vmm_sys_vm(void);
extern u32 __cdecl rdcu_vkd_force(const u8 *bytes, u32 count);
extern u32 __cdecl rdcu_vkd_owner(void);
extern u32 __cdecl rdcu_vmd_owner(void);
extern u32 __cdecl rdcu_vmm_priority_event(u32 vm, void *callback, u32 reference);
extern void __cdecl rdcu_vmm_cancel_priority(u32 handle);
extern void __cdecl rdcu_vmm_save_client(u32 vm, u32 *client, u32 *buffer);
extern void __cdecl rdcu_vmm_restore_client(u32 vm, u32 *client, u32 *buffer);
extern void __cdecl rdcu_vmm_begin_nest(u32 vm, u32 *client);
extern void __cdecl rdcu_vmm_end_nest(u32 vm, u32 *client);
extern void __cdecl rdcu_vmm_set_pm(u32 vm, u32 *client);
extern void __cdecl rdcu_vmm_set_v86(u32 vm, u32 *client);
extern void __cdecl rdcu_vmm_far_call(u32 vm, u32 *client, u32 selector, u32 offset);
extern void __cdecl rdcu_vmm_resume(u32 vm, u32 *client);
extern void __cdecl rdcu_input_event_thunk(void);
extern void __cdecl rdcu_mouse_event_thunk(void);
extern void rdcv_log(const char *line);
extern RDCU_MOUSE_OFFER *rdcu_vxd_mouse_offer(void);
extern int rdcu_vxd_offer_running(void);

typedef struct {
    u32 vm;
    u32 *client;
    u32 saved[RDCU_CLIENT_DWORDS];
} LIVE_CLIENT;

RDCU_VINPUT rdcu_win386_input;
#ifdef RDCU_TEST_HOLD
extern unsigned char rdcu_test_hold;
static int in_global_event;
static u32 probe_forced[2];     /* VKD given keys from inside a global event, and from elsewhere */
/* Hold 9: the switch to protected mode is refused, three times for each release owed; and once, inside
   a callback that gives Windows the right button, a report finds the pointer with another VM. */
#define REFUSALS 3
#define RIGHT_BUTTON 2
static int refusing, owner_changed;
static unsigned refusals;
static u32 other_owner;
#endif

static u32 vm_status(u32 vm)
{
    return rdcu_vinput_cb_status((const volatile u32 *)vm);
}

static const u8 *vm_memory(u32 vm)
{
    return rdcu_vinput_cb_memory((const volatile u32 *)vm);
}

/* The ops use the compiler's own convention; the wrappers are __cdecl. */
static u32 sys_vm(void)
{
    return rdcu_vmm_sys_vm();
}

static u32 kbd_owner(void)
{
    return rdcu_vkd_owner();
}

static u32 mouse_owner(void)
{
#ifdef RDCU_TEST_HOLD
    if (other_owner)
        return other_owner;
#endif
    return rdcu_vmd_owner();
}

static void cancel_global(u32 handle)
{
    vmm_cancel_event(handle);
}

static void cancel_priority(u32 handle)
{
    rdcu_vmm_cancel_priority(handle);
}

static void log_line(const char *line)
{
    rdcv_log(line);
}

static int offer_running(void)
{
    return rdcu_vxd_offer_running();
}

static void run_offer(RDCU_MOUSE_OFFER *offer)
{
    /* Binds the mailbox and opens PM registration (rdcuvmou.c). */
    rdcu_mouse_offer_run(offer);
}

static unsigned force(u32 focus, const u8 *bytes, unsigned count)
{
    /* VKD forces into its focus VM; the caller passes the focus it read. */
    (void)focus;
#ifdef RDCU_TEST_HOLD
    ++probe_forced[in_global_event ? 0 : 1];
    if (rdcu_test_hold == RDCU_PROBE)
        rdcu_probe_keys(probe_forced);
#endif
    return (unsigned)rdcu_vkd_force(bytes, count);
}

static u32 global_event(void)
{
    return vmm_global_event((void *)rdcu_input_event_thunk, 0);
}

static u32 priority_event(u32 vm, u32 reference)
{
    return rdcu_vmm_priority_event(vm, (void *)rdcu_mouse_event_thunk, reference);
}

static void set_leds(u32 indicators)
{
    HidSetLeds(indicators);
}

#ifdef RDCU_TEST_HOLD
/* Each callback looked at on both sides, by the client frame itself and VMM's own status. */
#define VM_PM_EXEC 0x20                 /* VMStat_PM_Exec, VMM.INC */
enum { CLIENT_RES = 3, CLIENT_EAX = 7, CLIENT_ERROR, CLIENT_EIP, CLIENT_CS, CLIENT_EFLAGS };       /* Client_Reg_Struc by dword */
#define CALLBACK_RAN 0x5244     /* AX as the test build of RDCUMOUS.DRV leaves it (rdcumous.asm) */
/* RF, set in a client by the fault that brought it into VMM, has been read clear after VMM's
   Restore_Client_State, in V86 and in protected mode, and on Windows 3.0 once read set where it
   had been clear, in protected mode. PUSHFD clears it in the image it
   pushes, so a program's PUSHFD shows no difference; system software can read it in a saved
   frame, as this probe does, and it decides whether an instruction breakpoint hits once.
   This comparison across save and restore cannot tell where it changed. This driver writes no
   flags of a client. A difference in RF alone, cleared or set, is not counted against the driver
   (rdcu_probe_rf_alone); each case is counted in the log (cleared: CBRF for V86, CBRFP for
   protected mode; set: CBRFS and CBRFSP), so that a reading shows them. RF with anything else that
   is compared counts, but for RF cleared beside the IOPL raise below.
   Windows 3.0 has also been read giving a V86 client's saved IOPL back as 3 where it had been
   0 at the save. This driver writes no flags of a client; a V86 program can neither set IOPL
   nor read it below 3. That one change, with everything else and the mode as before
   (rdcu_probe_iopl_only), is not counted either and each case is counted in the log
   (CBIOPL). */
#include "rdcuvpbc.h"
static u32 probe_regs[RDCU_CLIENT_DWORDS], probe_mode, probe_counts[4], probe_iopl;

static void probe_before(const LIVE_CLIENT *c)
{
    unsigned i;

    for (i = 0; i < RDCU_CLIENT_DWORDS; ++i)
        probe_regs[i] = c->client[i];
    probe_mode = vm_status(c->vm) & VM_PM_EXEC;
}

/* After the nested execution: pm is the mode it began in. A client that still stands at the
   callback's first instruction, or has not the sign of its last one, did not run it. */
static void probe_call(const LIVE_CLIENT *c, u32 pm, u16 selector, u16 offset)
{
    if (!pm || (c->client[CLIENT_EAX] & 0xFFFF) != CALLBACK_RAN || ((c->client[CLIENT_CS] & 0xFFFF) == selector && (c->client[CLIENT_EIP] & 0xFFFF) == offset))
        ++probe_counts[2];
    else
        ++probe_counts[probe_mode ? 0 : 1];
}

static void probe_after(const LIVE_CLIENT *c)
{
    static int told;                    /* differences said so far */
    static u32 rf_count[2][2];          /* RF cleared or set, by mode */
    u32 mode = vm_status(c->vm) & VM_PM_EXEC, mask = 0, first = 0;
    unsigned i, changed = mode != probe_mode;

    for (i = 0; i < RDCU_CLIENT_DWORDS; ++i) {
        u32 differs = probe_regs[i] ^ c->client[i];

        if (i != CLIENT_RES && i != CLIENT_ERROR && differs) {
            if (!mask)
                first = i;
            mask |= 1UL << i;
            changed = 1;
        }
    }
    if (changed && rdcu_probe_rf_alone(probe_regs, c->client, probe_mode, mode)) {
        static const char *const name[2][2] = { { "CBRF", "CBRFP" }, { "CBRFS", "CBRFSP" } };
        int set = !(probe_regs[CLIENT_EFLAGS] & EFLAGS_RF), pm = probe_mode != 0;

        changed = 0;
        rdcu_probe_rf(name[set][pm], ++rf_count[set][pm]);
    }
    if (changed && rdcu_probe_iopl_only(probe_regs, c->client, probe_mode, mode)) {
        changed = 0;
        rdcu_probe_iopl(++probe_iopl);
    }
    if (changed && told < 16) {
        u32 figures[5];

        ++told;
        figures[0] = mask;                  /* one bit a client dword */
        figures[1] = probe_mode << 16 | mode;
        figures[2] = first;
        figures[3] = probe_regs[first];
        figures[4] = c->client[first];
        rdcu_probe_diff(figures);
    }
    probe_counts[3] += changed;
    if (rdcu_test_hold == RDCU_PROBE)
        rdcu_probe_mouse(probe_counts);
}
#endif

static void save(void *client)
{
    LIVE_CLIENT *c = client;
#ifdef RDCU_TEST_HOLD
    probe_before(c);
    refusing = rdcu_test_hold == 9 && rdcu_win386_mouse.release_pending && refusals < REFUSALS;
    if (refusing) {
        ++refusals;
        rdcv_log("RDCU TEST HOLD 9 REFUSED\n");
    } else {
        refusals = 0;
    }
#endif
    rdcu_vmm_save_client(c->vm, c->client, c->saved);
}

static u32 status(void *client)
{
#ifdef RDCU_TEST_HOLD
    if (refusing)
        return vm_status(((LIVE_CLIENT *)client)->vm) & ~(u32)VM_PM_EXEC;
#endif
    return vm_status(((LIVE_CLIENT *)client)->vm);
}

static void set_pm(void *client)
{
    LIVE_CLIENT *c = client;
#ifdef RDCU_TEST_HOLD
    if (refusing)
        return;
#endif
    rdcu_vmm_set_pm(c->vm, c->client);
}

static void begin(void *client)
{
    LIVE_CLIENT *c = client;
    rdcu_vmm_begin_nest(c->vm, c->client);
}

static void call(void *client, u16 selector, u16 offset,
                 const RDCU_MOUSE_REPORT *report, u8 previous)
{
    LIVE_CLIENT *c = client;
#ifdef RDCU_TEST_HOLD
    u32 pm;
#endif

    rdcu_vinput_client_regs(c->client, report, previous);
    rdcu_vmm_far_call(c->vm, c->client, selector, offset);
#ifdef RDCU_TEST_HOLD
    pm = vm_status(c->vm) & VM_PM_EXEC;
#endif
    rdcu_vmm_resume(c->vm, c->client);
#ifdef RDCU_TEST_HOLD
    probe_call(c, pm, selector, offset);
    if (rdcu_test_hold == RDCU_PROBE || rdcu_test_hold == 9)
        rdcu_probe_buttons((u32)report->buttons, previous);
    if (rdcu_test_hold == 9 && !owner_changed && (report->buttons & RIGHT_BUTTON)) {
        owner_changed = 1;
        rdcv_log("RDCU TEST HOLD 9 OWNER\n");
        other_owner = c->vm + 1;        /* no VM's handle: neither none nor the System VM */
        rdcu_vinput_pointer(&rdcu_win386_input, 0, 0, 0, 0, 0, 0);
        other_owner = 0;
    }
#endif
}

static void end(void *client)
{
    LIVE_CLIENT *c = client;
    rdcu_vmm_end_nest(c->vm, c->client);
}

static void set_v86(void *client)
{
    LIVE_CLIENT *c = client;
    rdcu_vmm_set_v86(c->vm, c->client);
}

static void restore(void *client)
{
    LIVE_CLIENT *c = client;
    rdcu_vmm_restore_client(c->vm, c->client, c->saved);
#ifdef RDCU_TEST_HOLD
    probe_after(c);
#endif
}

static const RDCU_VMOUSE_EXEC live_exec = {
    save, status, set_pm, begin, call, end, set_v86, restore
};

static const RDCU_VINPUT_OPS live_ops = {
    sys_vm, kbd_owner, mouse_owner, vm_status, vm_memory,
    force, global_event, cancel_global, priority_event, cancel_priority,
    set_leds, log_line, offer_running, run_offer, &live_exec
};

static int input_closed;

/* Device_Init, after the offer is Prepared. Delivery stays closed. */
void rdcu_vinput_start(void)
{
    input_closed = 0;
    rdcu_vinput_init(&rdcu_win386_input, &live_ops, &rdcu_win386_mouse,
                     rdcu_vxd_mouse_offer(), &rdcu_mouse_input_open);
}

/* The deferred class tick. Delivery opens with the running offer. */
void rdcu_vinput_class_tick(void)
{
    RDCU_VINPUT *input = &rdcu_win386_input;

    if (!input->ops || input_closed)
        return;
    rdcu_vinput_advance(input);
    if (!input->admitted && rdcu_mouse_input_open &&
        input->offer && input->offer->phase == OFFER_RUNNING)
        rdcu_vinput_admit(input);
    rdcu_vinput_tick(input);
}

/* Sys_VM_Terminate and System_Exit, before the callback is retired. */
void rdcu_vinput_stop(void)
{
    input_closed = 1;
    rdcu_vinput_close(&rdcu_win386_input);
}

/* Schedule_Global_Event callback: EBX the current VM, EBP its client frame. */
void __cdecl rdcu_input_event_c(u32 vm, void *crs)
{
    (void)vm;
    (void)crs;
#ifdef RDCU_TEST_HOLD
    in_global_event = 1;
    if (rdcu_test_hold == 9 && rdcu_win386_mouse.waiting_for_pm)
        rdcv_log("RDCU TEST HOLD 9 ELIGIBLE\n");
#endif
    rdcu_vinput_event(&rdcu_win386_input);
#ifdef RDCU_TEST_HOLD
    in_global_event = 0;
#endif
}

/* Call_Priority_VM_Event callback in the System VM (VDAG31.TXT): EBX the
   VM, EBP the client frame, EDX the reference dword. */
void __cdecl rdcu_mouse_event_c(u32 vm, u32 *crs, u32 reference)
{
    LIVE_CLIENT client;

    client.vm = vm;
    client.client = crs;
    rdcu_vinput_mouse_event(&rdcu_win386_input, reference, &client);
}
