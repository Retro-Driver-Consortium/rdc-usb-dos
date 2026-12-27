/* See rdcuvprb.h. Each line on port E9h is "RDCU PROBE", its name and figures of eight hex
   digits, written with one call. */
#include "rdcuvprb.h"
#include "rdcuvexe.h"
#include "rdcuvdsk.h"

enum { CREATE_VM = 0x07, VM_INIT = 0x09, VM_NOT_EXECUTEABLE = 0x0B, DESTROY_VM = 0x0C };
enum { CLIENT_ESP = 12, CLIENT_SS = 13 };       /* Client_Reg_Struc by dword (VMM.INC) */
enum { CONTROL_STATUS, CONTROL_HIGH_LINEAR };    /* the VM's control block, as rdcuvdsk.c has it */
enum { ROW_FREE, ROW_LIVE, ROW_ENDED };

#define ROWS 32
#define VM_BYTES 0x110000UL     /* what CB_High_Linear shows of a VM */
#define CHUNK_PAGES 16
#define CHUNKS 64
#define PAGE_FIXED_ZERO 0x09UL
#define PUMP_LINE_MS 1000
#define HIGH_LINES 4
#define BRIEF_MS 1000

/* The VMs by the messages alone, apart from what the disk path asks VMM. A destroyed VM's
   memory stays known until another VM has the same. */
static struct {
    u32 vm, memory, life;       /* life: a number of its own for each VM */
    int state;
} rows[ROWS];

/* The marked call. */
static struct {
    u32 vm, number, began, ms, passes, wrote, late;
    int open, brief;
    volatile int holding;
} call;
static u32 chunks[CHUNKS];
static u32 lives;
static u32 running;             /* the number of the marked call whose request goes on */
static u32 pump_began, pump_passes;
static u32 return_vm, return_number;    /* the marked call that ended and has not returned yet */

static void say(const char *name, const u32 *values, unsigned count)
{
    char line[120];
    unsigned at = 0, i, digit;
    const char *from = "RDCU PROBE ";

    while (*from)
        line[at++] = *from++;
    while (*name)
        line[at++] = *name++;
    for (i = 0; i < count; ++i) {
        line[at++] = ' ';
        for (digit = 0; digit < 8; ++digit)
            line[at++] = "0123456789ABCDEF"[values[i] >> (28 - 4 * digit) & 15];
    }
    line[at++] = '\n';
    line[at] = 0;
    rdcv_log(line);
}

static int row_of(u32 vm)
{
    int i;

    for (i = 0; i < ROWS; ++i)
        if (rows[i].state != ROW_FREE && rows[i].vm == vm)
            return i;
    return -1;
}

static int row_new(u32 vm)
{
    int i = row_of(vm);

    if (i < 0)
        for (i = 0; i < ROWS && rows[i].state != ROW_FREE; ++i)
            ;
    if (i == ROWS)
        return -1;
    rows[i].vm = vm;
    rows[i].memory = 0;
    rows[i].life = ++lives;
    rows[i].state = ROW_LIVE;
    return i;
}

static void has_memory(u32 vm)
{
    u32 memory = ((const volatile u32 *)vm)[CONTROL_HIGH_LINEAR];
    int i, row = row_of(vm);

    if (row < 0)
        row = row_new(vm);              /* the System VM, which has no Create_VM */
    for (i = 0; i < ROWS; ++i)
        if (rows[i].memory == memory)
            rows[i].memory = 0;
    if (row >= 0)
        rows[row].memory = memory;
}

/* The marked call is over: the callback ended, or its VM was destroyed under it. */
static void over(const char *name, int on)
{
    u32 values[5];
    unsigned i;

    call.open = 0;
    return_vm = call.vm;                /* its callback still has to return, also after LOST */
    return_number = call.number;
    values[0] = call.number;
    values[1] = call.vm;
    values[2] = (u32)on;
    values[3] = call.wrote;
    values[4] = call.late;
    say(name, values, 5);
    for (i = 0; i < CHUNKS && chunks[i]; ++i) {
        vmm_page_free(chunks[i]);
        chunks[i] = 0;
    }
}

void rdcu_probe_vm(u32 message, u32 vm, u32 edx)
{
    u32 values[3];
    int row;

    if (rdcu_test_hold != RDCU_PROBE || message < CREATE_VM || message > DESTROY_VM)
        return;
    values[0] = message;
    values[1] = vm;
    values[2] = edx;
    say("VM", values, 3);
    if (message == CREATE_VM) {
        (void)row_new(vm);
        if (return_vm == vm)
            return_number = 0;          /* another VM under the handle */
    }
    if (message == VM_INIT)
        has_memory(vm);
    row = row_of(vm);
    if (row < 0)
        return;
    if (message == VM_NOT_EXECUTEABLE)
        rows[row].state = ROW_ENDED;
    if (message == DESTROY_VM) {
        rows[row].state = ROW_FREE;
        if (call.open && call.vm == vm)
            over("LOST", 0);
    }
}

static u32 word_at(const u8 *memory, u32 ss, u32 sp)
{
    const u8 *at = memory + (ss << 4) + (sp & 0xFFFF);

    return at[0] | (u32)at[1] << 8;
}

/* Fixed pages taken while the call's return frame waits on its VM's stack. */
static void take_memory(void)
{
    u32 phys, at, values[2];
    unsigned i;

    values[0] = 0;
    values[1] = rdcu_vmm_free_pages();
    for (i = 0; i < CHUNKS; ++i) {
        phys = at = 0;
        chunks[i] = vmm_page_alloc(CHUNK_PAGES, 0, 0, PAGE_FIXED_ZERO, &phys, &at);
        if (!chunks[i])
            break;
        values[0] += CHUNK_PAGES;
    }
    say("TAKEN", values, 2);
}

void rdcu_probe_request(u32 vm, u8 *memory, const u32 *client, unsigned command, u32 to, u32 bytes)
{
    u32 values[6], ss = client ? client[CLIENT_SS] & 0xFFFF : 0, sp = client ? client[CLIENT_ESP] & 0xFFFF : 0;

    if (rdcu_test_hold != RDCU_PROBE || command != 0x04 || !memory[0x4F1] || call.open || running)
        return;
    if (memory[0x4F3] & 2) {
        values[0] = (memory[0x4F4] | (u32)memory[0x4F5] << 8) << 4;
        if (!bytes || to < values[0] || to - values[0] >= 0x10000UL)
            return;
        values[0] = to;
        values[1] = bytes;
        say("SPAN", values, 2);
    }
    has_memory(vm);
    call.vm = vm;
    call.number = memory[0x4F1];
    call.ms = memory[0x4F2] * 1000UL;
    call.passes = call.wrote = call.late = 0;
    call.open = 1;
    running = call.number;
    memory[0x4F1] = 0;
    values[0] = call.number;
    values[1] = vm;
    values[2] = *(const volatile u32 *)vm;      /* CB_VM_Status */
    values[3] = (u32)memory;
    values[4] = ss << 16 | sp;
    values[5] = word_at(memory, ss, sp + 2) << 16 | word_at(memory, ss, sp);
    say("CALL", values, 6);
    if (memory[0x4F3] & 1)
        take_memory();
    call.brief = (memory[0x4F3] & 4) != 0;
    if (call.ms) {
        call.began = rdcv_ms();
        call.holding = !call.brief;
    }
}

u32 rdcu_probe_limit(u32 ms)
{
    return running && call.brief ? BRIEF_MS : ms;
}

int rdcu_probe_flush(void)
{
    u32 whole;

    if (rdcu_test_hold != RDCU_PROBE)
        return (rdcu_vsto_flush)();
    say("FLUSH", NULL, 0);
    whole = (u32)(rdcu_vsto_flush)();
    say("FLUSHED", &whole, 1);
    return (int)whole;
}

void rdcu_probe_buttons(u32 now, u32 was)
{
    u32 values[2];

    values[0] = now;
    values[1] = was;
    if (now != was)
        say("BUTTONS", values, 2);
}

void rdcu_probe_drain(void)
{
    say("DRAIN", &running, 1);
}

void rdcu_probe_enter(u32 vm)
{
    if (call.open && call.vm != vm)
        say("INSIDE", &vm, 1);
}

int rdcu_probe_held(void)
{
    u32 values[3];

    if (!call.holding)
        return 0;
    if (!call.passes++)                 /* posted, and looked at by the work stack */
        say("HOLD", &call.number, 1);
    values[2] = rdcv_ms() - call.began;
    if (values[2] < call.ms)
        return 1;
    call.holding = 0;
    values[0] = call.number;
    values[1] = call.passes;
    say("GO", values, 3);
    return 0;
}

void rdcu_probe_done(void)
{
    if (!running)
        return;
    say("DONE", &running, 1);
    running = 0;
}

void rdcu_probe_dropped(int posted)
{
    if (running)
        say(posted ? "DROPPED" : "REFUSED", &running, 1);
    running = call.holding = 0;
}

void rdcu_probe_end(u32 vm, int on)
{
    if (!call.open || call.vm != vm)
        return;
    over("END", on);
}

void __cdecl rdcu_probe_return(u32 vm, u32 on)
{
    u32 values[3];

    if (!return_number || return_vm != vm)
        return;
    values[0] = return_number;
    values[1] = vm;
    values[2] = on;
    return_number = 0;
    say("RET", values, 3);
}

/* Every byte the disk path writes to a VM goes through here (rdcuvdsk.c). The copy may page,
   and its VM end meanwhile, so the VM is looked at on both sides of it. */
void rdcu_probe_copy(void *to, const void *from, u32 bytes)
{
    int i, row = -1, late = 0;
    u32 life = 0, vm = 0;

    for (i = 0; i < ROWS; ++i)
        if (rows[i].memory && (u32)to - rows[i].memory < VM_BYTES)
            row = i;
    if (row >= 0) {
        late = rows[row].state != ROW_LIVE;
        life = rows[row].life;
        vm = rows[row].vm;
    }
    (rdcu_vm_copy)(to, from, bytes);
    if (row < 0)
        return;
    if (late || rows[row].state != ROW_LIVE || rows[row].life != life) {
        ++call.late;
        say("LATE", &vm, 1);
    } else if (call.open && rows[row].vm == call.vm) {
        ++call.wrote;
    }
}

void rdcu_probe_high(unsigned command, u32 linear)
{
    static unsigned told[2];
    u32 values[2];

    if (rdcu_test_hold != RDCU_PROBE || linear < 0x100000UL || told[command != 0x04] == HIGH_LINES)
        return;
    ++told[command != 0x04];
    values[0] = command;
    values[1] = linear;
    say("HIGH", values, 2);
}

void rdcu_probe_mouse(const u32 counts[4])
{
    say("MOUSE", counts, 4);
}

/* A callback after which the client was not as before (the first 16): what differs. */
void rdcu_probe_diff(const u32 figures[5])
{
    say("CBDIFF", figures, 5);
}

/* A V86 client's saved IOPL raised and nothing else: how many callbacks so far. */
void rdcu_probe_iopl(u32 count)
{
    say("CBIOPL", &count, 1);
}

/* RF cleared or set after a callback: how many so far of each kind, where RF was the only
   difference. */
void rdcu_probe_rf(const char *name, u32 count)
{
    say(name, &count, 1);
}

void rdcu_probe_keys(const u32 counts[2])
{
    say("KEYS", counts, 2);
}

/* Once a second: the passes and the time they took, and who owns the critical section. */
void rdcu_probe_pump(void)
{
    u32 values[4], now = rdcv_ms();

    if (rdcu_test_hold != RDCU_PROBE)
        return;
    ++pump_passes;
    if (now - pump_began < PUMP_LINE_MS)
        return;
    values[0] = pump_passes;
    values[1] = now - pump_began;
    values[2] = rdcu_vmm_critical_owner(&values[3]);
    say("PUMP", values, 4);
    pump_began = now;
    pump_passes = 0;
}
