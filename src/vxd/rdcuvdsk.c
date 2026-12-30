/* The USB disks and CD drives inside Windows (design record 0010, sections 9 and 21).

   The resident stubs of RDCUDOS.SYS far-call the V86 callback with one of
   DOS's device requests, an INT 13h call or a request of the CD device, and it is complete when the call
   returns. It runs in the calling VM, inside the critical section. The
   caller's memory is copied while neither the pump's guard nor a lock is
   held, since it may page; the block layer runs on the work stack and sees
   only this file's memory. */
#include "rdcuvdsk.h"
#include "rdcuvsvc.h"
#include "rdcuvfwd.h"
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcuapi.h"
#include "rdcuvprt.h"
#include "rdcuvapi.h"
#include "rdcuvsft.h"
#include "rdcucdif.h"
#include "rdcuvnvm.h"
#ifdef RDCU_TEST_HOLD
#include "rdcuvprb.h"
#define rdcu_vm_copy(to, from, bytes) rdcu_probe_copy(to, from, bytes)
#define rdcu_vsto_flush() rdcu_probe_flush()
#endif

enum { REQUEST_IDLE, REQUEST_POSTED, REQUEST_RUNNING };
enum { KIND_DOS, KIND_BIOS, KIND_CD, KIND_FLUSH, KIND_API, KIND_GONE, KIND_LOOK };

/* Client_Reg_Struc by dword (VMM.INC). */
enum { CLIENT_ESI = 1, CLIENT_EBX = 4, CLIENT_EDX = 5, CLIENT_ECX = 6, CLIENT_EAX = 7,
       CLIENT_ESP = 12, CLIENT_SS = 13, CLIENT_ES = 14, CLIENT_DS = 15 };
/* The stub's stack at the callback: the far return, the selector, and for
   INT 13h its caller's IP, CS and flags. */
enum { STACK_SELECTOR = 4, STACK_FLAGS = 10 };

/* The VM's control block by dword, and a status bit (VMM.INC). */
enum { CONTROL_STATUS, CONTROL_HIGH_LINEAR };
#define VMSTAT_NOT_EXECUTEABLE 0x10UL
#define SECTOR 512UL
#define DATA_SECTORS (RDCU_FWD_PAYLOAD_MAX / SECTOR)
#define DATA_PAGES (RDCU_FWD_PAYLOAD_MAX / 4096)
#define PAGE_FIXED_ZERO 0x09UL
#define MEDIA_NOT_READY 0x8102u
#define READ_FAULT 0x810Bu
#define BIOS_INVALID 0x01u
#define BIOS_NOT_FOUND 0x04u
#define BIOS_BOUNDARY 0x09u
#define BIOS_GONE 0x80u
#define BIOS_BUSY 0xAAu

/* The request the work stack has. A caller fills it while it is idle. One
   given up stays with the work stack until its command ends, on this memory. */
static struct {
    volatile int state, given_up, done;
    unsigned kind, disk, write, status, untold;
    u32 lba, sectors;
    u8 packet[RDCU_FWD_PACKET];
    /* a call of a part's function: its own copy of the block, and the buffer in data */
    const struct rdcu_vpart *part;
    struct rdcu_apireq api;
    struct rdcu_vcaller caller;
    volatile int caller_gone;   /* its machine ended; the handle may be another's by now */
    u32 drives, generation;     /* KIND_LOOK's answer */
} request;
/* The request's buffer. Taken at Device_Init and kept until Windows ends, since a
   given-up request or a caller's copy may use it past the close. It is not in the
   image: Windows 3.0 refuses a start whose VxDs are too large together (record 0010,
   section 22.7). */
static u32 *data;

static volatile RDHO_BLOCK *offer;
/* The driver's own memory in the VM, checked with the offer. It stays where it is for the
   whole session, and a call that is inside when the entry closes is held to it too. */
static u32 resident_linear, resident_bytes;
static u32 callback;
static volatile int open;
static u32 serial;              /* one for each call */
/* The call the buffer belongs to, from before its first byte is copied to after
   its last, and the VM of it. A copy may page, and another call come meanwhile. */
static volatile u32 owner, owner_vm;
static u8 bios_status[RDHO_BIOS_MAX];
/* The CD units, a bit each, whose medium change was asked for and the answer not yet
   given. The drive forgets the change as it answers. */
static u32 cd_untold;

static int buffer_ready(void)
{
    u32 phys = 0, at = 0;

    if (!data && vmm_page_alloc(DATA_PAGES, 0, 0, PAGE_FIXED_ZERO, &phys, &at))
        data = (u32 *)at;
    return data != NULL;
}

/* Device_Init, with the heap in place. */
int rdcu_vdisk_prepare(volatile RDHO_BLOCK *block, void *control, RDCU_U32 linear)
{
    open = 0;
    offer = NULL;
    callback = 0;
    resident_linear = (u32)block->resident_segment << 4;
    resident_bytes = block->resident_bytes;
    if (!buffer_ready() || !rdcu_vsto_adopt(block, control, linear))
        return 0;
    callback = rdcu_vmm_v86_callback((void *)rdcu_v86_call_thunk);
    if (callback)
        offer = block;
    return callback != 0;
}

void rdcu_vdisk_open(void)
{
    if (!offer || open || offer->result.phase != RDHO_RUNNING)
        return;
    /* the devices stopped before Windows are stopped again here */
    rdcu_stop_rows_use(rdcu_stop_tables);
    rdcu_stopped_hand_over();
    rdcu_vsto_open();
    open = 1;
    offer->result.v86_entry.offset = (RDCU_U16)callback;
    offer->result.v86_entry.segment = (RDCU_U16)(callback >> 16);
}

/* The entry is taken back by the caller, which publishes the exit. */
void rdcu_vdisk_close(void)
{
    if (!offer)
        return;
    open = 0;
    offer = NULL;
    rdcu_vsto_close();
    rdcu_stopped_hand_over();           /* and the DOS driver stops them again */
}

int rdcu_vdisk_pending(void)
{
    return request.state == REQUEST_POSTED;
}

int rdcu_vdisk_given_up(void)
{
    return request.given_up;
}

/* A request for a disk DOS had waits until it is back or missed. */
static int awaited(void)
{
#ifdef RDCU_TEST_HOLD
    if (rdcu_probe_held())
        return 1;
#endif
    if (request.kind == KIND_DOS)
        return rdcu_vsto_awaited(0, request.packet[1]);
    if (request.kind == KIND_CD)
        return rdcu_vsto_cd_awaited(request.packet[1]);
    return request.kind == KIND_BIOS && rdcu_vsto_awaited(1, request.disk);
}

static int runs(u32 vm)
{
    return rdcu_vmm_vm_valid(vm) &&
           !(((const volatile u32 *)vm)[CONTROL_STATUS] & VMSTAT_NOT_EXECUTEABLE);
}

void rdcu_vdisk_service(void)
{
    if (!offer)
        return;
    rdcu_vpart_service(rdcv_ms());
    /* The flush asks the disks as they were: one gone by then is not flushed. */
    if (request.state != REQUEST_POSTED || request.kind != KIND_FLUSH)
        rdcu_vsto_watch();
    if (request.state != REQUEST_POSTED || awaited())
        return;
    request.state = REQUEST_RUNNING;
    switch (request.kind) {
    case KIND_DOS:
        rdcu_vsto_dos(request.packet, data);
        break;
    case KIND_BIOS:
        request.status = rdcu_vsto_bios(request.disk, request.write, request.lba, request.sectors, data);
        break;
    case KIND_CD:
        rdcu_vsto_cd(request.packet, data, request.untold != 0);
        break;
    case KIND_LOOK:
        request.status = rdcu_vapi_look(request.api.arg0, &request.drives, &request.generation);
        break;
    case KIND_API:
        /* The caller's machine may have ended since the post, and its parts been
           told just above: nothing is opened for it. */
        if (request.caller_gone || !runs(request.caller.vm)) {
            request.status = RDCU_E_AWAY;
            break;
        }
        if (request.part == NULL)           /* the core's own (section 24) */
            request.status = rdcu_vapi_call(offer, &request.api, request.api.buf ? data : NULL);
        else
            request.status = rdcu_vpart_call(request.part, &request.api,
                                             request.api.buf && !rdcu_vpart_ringed(&request.api) ? data : NULL,
                                             &request.caller);
        break;
    case KIND_GONE:                             /* the parts were told above */
        break;
    default:
        rdcu_vpart_stop(0);
        request.status = (unsigned)rdcu_vsto_flush();
        if (request.status < 2) request.status = !request.status;   /* 0 done, 1 not, 2 disks gone */
        break;
    }
    /* record 0002, section 4.55: a removal's failure that no caller gets, past the bound
       or its machine ended, is told by the next */
    if (request.kind == KIND_API && request.status == RDCU_E_IO && (request.given_up || request.caller_gone) &&
        rdcu_vapi_eject(&request.api))
        rdcu_vapi_unheard();
    request.done = 1;
    request.given_up = 0;
    request.state = REQUEST_IDLE;
#ifdef RDCU_TEST_HOLD
    rdcu_probe_done();
#endif
}

static int finished(void *context)
{
    (void)context;
    return request.done;
}

/* Under the guard, so the work stack is parked. */
static void give_up(void *context)
{
    (void)context;
    if (request.state == REQUEST_RUNNING) {
        request.given_up = 1;
        if (rdcu_vnvm) rdcu_vnvm->given_up();
    } else
        request.state = REQUEST_IDLE;
#ifdef RDCU_TEST_HOLD
    if (!request.given_up)
        rdcu_probe_dropped(1);
#endif
}

/* The request filled by the caller, run to its end. 0: not completed. */
static int run(unsigned kind, u32 ms)
{
    int ended;

#ifdef RDCU_TEST_HOLD
    ms = rdcu_probe_limit(ms);
#endif
    if (rdcv_sync_begin() != RDCV_OK) {
#ifdef RDCU_TEST_HOLD
        rdcu_probe_dropped(0);
#endif
        return 0;
    }
    request.kind = kind;
    request.done = 0;
    request.state = REQUEST_POSTED;
    rdcu_exec_hurry(1);
    rdcu_exec_wake(0);
    ended = rdcv_pump_until(finished, give_up, NULL, rdcu_clock_span(ms)) == 1;
    rdcu_exec_hurry(0);
    if (ended)
        return 1;
    rdcv_log("USB disk: a request was given up\n");
    return 0;
}

/* rdcuvmm.asm: the flush's result, its INT 24h hook taken, the hook answering. */
unsigned char rdcu_dos_fail, rdcu_dos_hooked, rdcu_dos_guard;
u32 rdcu_dos_lol;                       /* the List of Lists, linear, as last asked */
extern int __cdecl rdcu_vmm_dos_flush(void);

/* One limit for a request still out and the caches. */
int rdcu_vdisk_flush(void)
{
    u32 began = rdcv_ms(), limit = rdcu_clock_span(RDCU_FLUSH_MS), spent;
    int flushed, held = 0, drained = 1;

#ifdef RDCU_TEST_HOLD
    if (open && request.state != REQUEST_IDLE)
        rdcu_probe_drain();
#endif
    if (!open)
        return 1;
    /* A request still out ends first: while it is, the entry takes no other,
       and the writes asked for below would be refused. */
    if (request.state != REQUEST_IDLE) {
        drained = 0;
        if (rdcv_sync_begin() == RDCV_OK) {
            request.done = 0;
            drained = rdcv_pump_until(finished, NULL, NULL, limit) == 1;
        }
    }
    spent = rdcv_ms() - began;
    /* Then what DOS and SMARTDRV hold for a disk, while the entry takes it. */
    if (drained && rdcu_vmm_dos_flush())
        held = 1;
    open = 0;                   /* no new request */
    offer->result.v86_entry.offset = 0;
    offer->result.v86_entry.segment = 0;
    if (!drained)
        return 0;
    flushed = 0;
    if (spent < limit && run(KIND_FLUSH, limit - spent))
        flushed = request.status == 0 ? 1 : request.status == 2 ? 2 : 0;
    if (flushed != 1 || held)
        rdcv_log("USB disk: a cache was not written\n");
    return held ? 0 : flushed;
}

/* The buffer taken for a call. 0: another call has it, or a request given up. */
static u32 claim(u32 vm)
{
    if (owner || request.state != REQUEST_IDLE || !open || offer->result.phase != RDHO_RUNNING)
        return 0;
    if (!++serial)
        ++serial;
    owner_vm = vm;
    owner = serial;
    return serial;
}

/* 1 while the call may go on after a copy: Windows still has USB and its VM was not ended. */
static int current(u32 mine)
{
    return owner == mine && open && offer->result.phase == RDHO_RUNNING;
}

static int run(unsigned kind, u32 ms);

/* The VM of a call may be ended while the call is held in a page fault, and the call
   never come back. */
void rdcu_vdisk_vm_gone(RDCU_U32 vm)
{
    if (owner && owner_vm == vm)
        owner = 0;
    if (request.state != REQUEST_IDLE && request.caller.vm == vm)
        request.caller_gone = 1;
    rdcu_vpart_ring_drop(vm);
    /* At once where the worker is free: a part lets go before the machine's memory goes. Only
       for a machine that called a part: the worker may be long in a device's start-up, and
       every DOS box would wait for it as it ends. */
    if (rdcu_vpart_vm_gone(vm) && open && request.state == REQUEST_IDLE)
        (void)run(KIND_GONE, RDCU_GONE_MS);
}


/* System_Exit with no ordered stop: the parts are told, once. */
void rdcu_vdisk_fatal(void)
{
    rdcu_vpart_lost();
}

/* The calling VM's memory, each access bounded as a request's data is. 0: refused. */
typedef struct {
    u32 vm;
    u8 *memory;
    RDCU_FWD_LIMITS limits;
} CALLER;

static int get(const CALLER *c, void *to, u32 linear, u32 bytes)
{
    if (rdcu_fwd_span(&c->limits, linear, bytes, RDCU_FWD_IN) != RDCU_E_OK)
        return 0;
    rdcu_vm_copy(to, c->memory + linear, bytes);
    return 1;
}

static int put(const CALLER *c, u32 linear, const void *from, u32 bytes)
{
    if (rdcu_fwd_span(&c->limits, linear, bytes, RDCU_FWD_OUT) != RDCU_E_OK)
        return 0;
    rdcu_vm_copy(c->memory + linear, from, bytes);
    return 1;
}

static void not_moved(u8 *packet)
{
    if (packet[2] == 0x04 || packet[2] == 0x08 || packet[2] == 0x09)
        packet[0x12] = packet[0x13] = 0;
}

static void set_status(u8 *packet, unsigned status)
{
    packet[3] = (u8)status;
    packet[4] = (u8)(status >> 8);
}

/* A write that is not known complete is an error, never a success. */
static unsigned given_up_status(unsigned command)
{
    return command == 0x04 ? READ_FAULT : command == 0x08 || command == 0x09 ? 0x810Au : MEDIA_NOT_READY;
}

static void dos_call(const CALLER *c, const u32 *client)
{
    u8 packet[RDCU_FWD_PACKET] = {0};
    RDCU_FWD_PLAN plan;
    u32 at = rdcu_fwd_linear(client[CLIENT_ES] << 16 | (client[CLIENT_EBX] & 0xFFFF)), length, mine = 0;
    unsigned i, status = 0;
    int error, dropped = 0;

    /* A packet without room for its status, or not the caller's to have written, gets none. */
    if (!get(c, packet, at, 1))
        return;
    length = packet[0] < sizeof(packet) ? packet[0] : sizeof(packet);
    if (length < 5 || rdcu_fwd_span(&c->limits, at, length, RDCU_FWD_OUT) != RDCU_E_OK ||
        !get(c, packet, at, length))
        return;
    packet[0] = (u8)length;
    error = rdcu_fwd_plan(&c->limits, packet, &plan);
    if (error != RDCU_E_OK) {
        status = rdcu_fwd_dos_status(error);
    } else if ((mine = claim(c->vm)) == 0) {
        status = MEDIA_NOT_READY;
        dropped = 1;
    } else {
        if (plan.access & RDCU_FWD_IN)
            rdcu_vm_copy(data, c->memory + plan.linear, plan.bytes);
        if (!current(mine)) {
            status = MEDIA_NOT_READY;
            dropped = 1;
        } else {
            for (i = 0; i < sizeof(packet); ++i)
                request.packet[i] = packet[i];
#ifdef RDCU_TEST_HOLD
            rdcu_probe_request(c->vm, c->memory, client, packet[2], plan.linear, plan.bytes);
#endif
            if (run(KIND_DOS, RDCU_DISK_MS))
                for (i = 0; i < sizeof(packet); ++i)
                    packet[i] = request.packet[i];
            else {
                status = given_up_status(packet[2]);
                /* one begun goes on, and tells of its own failure (blk_write_abs) */
                dropped = request.state != REQUEST_RUNNING;
            }
        }
    }
    if (dropped && open)
        rdcu_vsto_dropped(packet);
    if (runs(c->vm)) {
        if (!status && (plan.access & RDCU_FWD_OUT) && !(packet[4] & 0x80))
            rdcu_vm_copy(c->memory + plan.linear, data, plan.bytes);
#ifdef RDCU_TEST_HOLD
        if (!status && plan.access && !(packet[4] & 0x80))
            rdcu_probe_high(packet[2], plan.linear);
#endif
        if (status) {
            set_status(packet, status);
            not_moved(packet);
        }
        for (i = 0; i < plan.fields; ++i)
            (void)put(c, at + plan.field[i].offset, packet + plan.field[i].offset, plan.field[i].bytes);
    }
    if (mine && owner == mine)
        owner = 0;
}

static unsigned get16(const u8 *p)
{
    return p[0] | (unsigned)p[1] << 8;
}

static void put16(u8 *p, unsigned value)
{
    p[0] = (u8)value;
    p[1] = (u8)(value >> 8);
}

static void put32(u8 *p, u32 value)
{
    p[0] = (u8)value;
    p[1] = (u8)(value >> 8);
    p[2] = (u8)(value >> 16);
    p[3] = (u8)(value >> 24);
}

static u32 get32(const u8 *p)
{
    return p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}

/* One request of the CD device on the work stack. Returns its status word. */
static unsigned cd_run(const u8 *packet, int asks_change, u32 ms)
{
    u32 unit = packet[1] < RDHO_CD_MAX ? 1UL << packet[1] : 0;
    unsigned i;

    for (i = 0; i < RDCU_FWD_PACKET; ++i)
        request.packet[i] = packet[i];
    request.untold = (cd_untold & unit) != 0;
    if (asks_change)
        cd_untold |= unit;
    if (!run(KIND_CD, ms))
        return packet[2] == RDCU_FWD_CD_READ ? READ_FAULT : MEDIA_NOT_READY;
    return get16(request.packet + 3);
}

/* READ LONG, in pieces of the buffer. moved: how many sectors are the caller's. */
static unsigned cd_read(const CALLER *c, u8 *packet, u32 mine, u32 *moved)
{
    u32 linear = rdcu_fwd_linear(get32(packet + 14)), start = get32(packet + 20), left = get16(packet + 18);
    u32 sector = packet[24] ? RDCU_CD_RAWSECT : RDCU_CD_SECTOR, piece, bytes, began = rdcv_ms(), spent;
    u32 limit = rdcu_clock_span(RDCU_DISK_MS);
    unsigned status;

    if (packet[13] == 1) {                              /* Red Book: each piece has its own start */
        start = RdcuCdMsfToLba(start);
        packet[13] = 0;
    }
    do {
        piece = left > RDCU_FWD_PAYLOAD_MAX / sector ? RDCU_FWD_PAYLOAD_MAX / sector : left;
        bytes = piece * sector;
        if (rdcu_fwd_span(&c->limits, linear, bytes, RDCU_FWD_OUT) != RDCU_E_OK)
            return rdcu_fwd_dos_status(RDCU_E_DENIED);
        if (!current(mine))
            return MEDIA_NOT_READY;
        spent = rdcv_ms() - began;
        if (spent >= limit)
            return READ_FAULT;
        put16(packet + 18, piece);
        put32(packet + 20, start);
        status = cd_run(packet, 0, limit - spent);
        if (status & 0x8000)
            return status;
        if (!runs(c->vm))
            return MEDIA_NOT_READY;
        rdcu_vm_copy(c->memory + linear, data, bytes);
        *moved += piece;
        linear += bytes;
        start += piece;
        left -= piece;
    } while (left);
    return status;
}

/* Any other request. Its IOCTL control block is read once, its code first. A caller whose
   count says that its block is shorter than the code's is refused. */
static unsigned cd_other(const CALLER *c, const u8 *packet, u32 mine, int *asks_change)
{
    int answers = packet[2] == RDCU_FWD_CD_IOCTL_IN;
    u32 linear = rdcu_fwd_linear(get32(packet + 14)), bytes = 0;
    u8 *block = (u8 *)data, code = 0;
    unsigned status;

    if (answers || packet[2] == RDCU_FWD_CD_IOCTL_OUT) {
        if (!get(c, &code, linear, 1))
            return rdcu_fwd_dos_status(RDCU_E_DENIED);
        bytes = rdcu_fwd_cd_block(packet[2], code);
        if (get16(packet + 18) < bytes)
            return rdcu_fwd_dos_status(RDCU_E_BADARG);
        if (rdcu_fwd_span(&c->limits, linear, bytes, answers ? RDCU_FWD_OUT : RDCU_FWD_IN) != RDCU_E_OK)
            return rdcu_fwd_dos_status(RDCU_E_DENIED);
        block[0] = code;
        rdcu_vm_copy(block + 1, c->memory + linear + 1, bytes - 1);
    }
    if (!current(mine))
        return MEDIA_NOT_READY;
    *asks_change = answers && code == RDCU_FWD_CD_CHANGED;
#ifdef RDCU_TEST_HOLD
    rdcu_probe_request(c->vm, c->memory, NULL, 0x04, 0, 0);
#endif
    status = cd_run(packet, *asks_change, RDCU_DISK_MS);
    if (answers && !(status & 0x8000) && runs(c->vm))
        rdcu_vm_copy(c->memory + linear, block, bytes);
    return status;
}

/* at: the header RDCUCD.SYS was given. Only its status is written, and the count of a
   read, and nothing past the length the caller gave. RDCUCD.SYS does not know the caller's
   own length, so a command whose header says it is shorter than its fields is refused. Returns the interface's answer,
   RDCU_E_OK only for a header with its status. need: with RDCU_E_SMALL, the bytes the
   command takes, as DOS names them. */
static unsigned cd_request(const CALLER *c, u32 at, u32 length, u32 *need)
{
    u8 packet[RDCU_FWD_PACKET] = {0};
    u32 bytes, mine = 0, moved = 0;
    unsigned status, answer = RDCU_E_DENIED;
    int asks_change = 0;

    *need = RDCU_CDREQ_MIN;
    /* as DOS (rdcuapi.c): no buffer, or a buffer or header short of a request header, is
       RDCU_E_SMALL; address 0 is no buffer */
    if (length < RDCU_CDREQ_MIN || !at)
        return RDCU_E_SMALL;
    if (!get(c, packet, at, RDCU_CDREQ_MIN))
        return answer;
    if (packet[0] < RDCU_CDREQ_MIN)
        return RDCU_E_SMALL;
    bytes = rdcu_fwd_cd_packet(packet[2]);
    if (length < bytes) {
        *need = bytes;
        return RDCU_E_SMALL;
    }
    /* a header short of its command's fields: they are not read, its status word alone
       is written */
    if (packet[0] < bytes) {
        put16(packet + 3, rdcu_fwd_dos_status(RDCU_E_BADARG));
        if (runs(c->vm) && rdcu_fwd_span(&c->limits, at + 3, 2, RDCU_FWD_OUT) == RDCU_E_OK &&
            put(c, at + 3, packet + 3, 2))
            answer = RDCU_E_OK;
        return answer;
    }
    if (!get(c, packet + RDCU_CDREQ_MIN, at + RDCU_CDREQ_MIN, bytes - RDCU_CDREQ_MIN) ||
        rdcu_fwd_span(&c->limits, at, bytes, RDCU_FWD_OUT) != RDCU_E_OK)
        return answer;
    if ((mine = claim(c->vm)) == 0)
        status = MEDIA_NOT_READY;
    else if (packet[2] == RDCU_FWD_CD_READ)
        status = cd_read(c, packet, mine, &moved);
    else
        status = cd_other(c, packet, mine, &asks_change);
    if (runs(c->vm)) {
        put16(packet + 3, status);
        put16(packet + 18, moved);
        if (packet[2] == RDCU_FWD_CD_READ)
            (void)put(c, at + 18, packet + 18, 2);
        if (put(c, at + 3, packet + 3, 2))
            answer = RDCU_E_OK;
        if (asks_change && !(status & 0x8000) && packet[1] < RDHO_CD_MAX)
            cd_untold &= ~(1UL << packet[1]);
    }
    if (mine && owner == mine)
        owner = 0;
    return answer;
}

/* ES:BX is the interface's request block. RDCU_FN_CDREQ alone is served here: a block
   for any other function gets RDCU_E_BADFN, as an unknown one does in DOS. The shell has set its status to
   RDCU_E_DENIED, which stands where nothing is written here. */
static void cd_call(const CALLER *c, const u32 *client)
{
    struct rdcu_apireq call;
    u32 need = 0;
    u32 at = rdcu_fwd_linear(client[CLIENT_ES] << 16 | (client[CLIENT_EBX] & 0xFFFF));

    if (!get(c, &call, at, sizeof(call)))
        return;
    /* the arguments it does not read are 0, as in DOS (rdcuapi.c) */
    call.status = (unsigned short)(call.fn != RDCU_FN_CDREQ ? RDCU_E_BADFN :
                                   (call.arg0 | call.arg1 | call.arg2 | call.rsv) ? RDCU_E_BADARG :
                                   cd_request(c, rdcu_fwd_linear(call.buf), call.buflen, &need));
    call.retlen = call.status == RDCU_E_SMALL ? need : 0;
    if (runs(c->vm)) {
        (void)put(c, at + RDCU_REQ_RETLEN, &call.retlen, sizeof(call.retlen));
        (void)put(c, at + RDCU_REQ_STATUS, &call.status, sizeof(call.status));
    }
}

/* One machine's memory for the look at DOS's file tables. */
static int sft_read(void *context, unsigned long linear, void *to, unsigned n)
{
    return get((const CALLER *)context, to, linear, n);
}

/* 1: no machine has a file open on the drives; reason: why not, for retlen. Each
   machine is read through its own memory, since Windows gives a DOS session file
   entries of its own (PerVMFiles=). The critical section is held, so that none
   runs meanwhile. */
static int files_closed(const CALLER *caller, u32 drives, u32 *reason)
{
    CALLER c = *caller;
    u32 vm = caller->vm, left;
    int found;

    for (left = 64; left; --left) {
        if (runs(vm)) {
            c.vm = vm;
            c.memory = (u8 *)((const volatile u32 *)vm)[CONTROL_HIGH_LINEAR];
            found = rdcu_sft_open(sft_read, &c, rdcu_dos_lol, drives);
            if (found != RDCU_SFT_NONE) {
                *reason = found == RDCU_SFT_OPEN ? RDCU_EJECT_FILES : RDCU_EJECT_UNKNOWN;
                return 0;
            }
        }
        vm = rdcu_vmm_next_vm(vm);
        if (vm == caller->vm)
            return 1;
    }
    *reason = RDCU_EJECT_UNKNOWN;
    return 0;
}

/* RDCU_FN_USBEJECT before the stop (section 24.4): which drives the device has, on
   the work stack; Windows' and the paging file's refused; DOS's and SMARTDRV's
   buffers written, with the buffer let go, since those writes come back here;
   then the files of every machine. RDCU_E_OK: go on, *generation the device's. */
static unsigned before_eject(const CALLER *c, const struct rdcu_apireq *call, u32 *generation, u32 *reason)
{
    u32 mine;
    unsigned status = RDCU_E_BUSY;

    *reason = 0;
    if ((mine = claim(c->vm)) == 0)
        return RDCU_E_BUSY;
    request.api = *call;
    request.caller.vm = c->vm;
    request.caller_gone = 0;
    if (run(KIND_LOOK, RDCU_DISK_MS))
        status = request.status;
    if (owner == mine)
        owner = 0;
    if (status != RDCU_E_OK)
        return status;
    *generation = request.generation;
    if (request.drives & RDCU_VAPI_UNTOLD) {
        *reason = RDCU_EJECT_UNKNOWN;   /* files on a disc are not in the file tables */
        return RDCU_E_DENIED;
    }
    if (request.drives & rdcu_win_drives) {
        *reason = RDCU_EJECT_WINDOWS;
        return RDCU_E_DENIED;
    }
    if (rdcu_vmm_dos_flush_here()) {
        *reason = RDCU_EJECT_BUSY;
        return RDCU_E_DENIED;
    }
    if (!files_closed(c, request.drives, reason))
        return RDCU_E_DENIED;
    return RDCU_E_OK;
}

/* A call of the programming interface for a part (section 23), or one of the
   core's own (section 24). With no part for
   the function nothing is read past the block and nothing written: the status the
   shell set, RDCU_E_AWAY, stands. */
static void api_call(const CALLER *c, const u32 *client)
{
    struct rdcu_apireq call;
    const struct rdcu_vpart *part;
    u32 at = rdcu_fwd_linear(client[CLIENT_ES] << 16 | (client[CLIENT_EBX] & 0xFFFF));
    u32 buf = 0, mine, wrote, told = 0;
    unsigned status = RDCU_E_BADARG;
    u32 first = 0, pages = 0, generation = 0, reason = 0;
    int ring, core;

    if (!get(c, &call, at, sizeof(call)))
        return;
    core = rdcu_vapi_core(&call);
    part = core ? NULL : rdcu_vpart_of(&call);
    if ((!core && part == NULL) ||
        rdcu_fwd_span(&c->limits, at, sizeof(call), RDCU_FWD_OUT) != RDCU_E_OK)
        return;
    if (call.buf)
        buf = rdcu_fwd_linear(call.buf);
    else
        call.buflen = 0;
    /* A ring given without its length, as DOS takes it: to the end of its segment. */
    if (rdcu_vpart_ringed(&call) && call.buf && !call.buflen)
        call.buflen = 0x10000UL - (call.buf & 0xFFFF);
    if (call.buflen <= RDCU_FWD_PAYLOAD_MAX &&
        (!call.buflen || rdcu_fwd_span(&c->limits, buf, call.buflen, RDCU_FWD_IN | RDCU_FWD_OUT) == RDCU_E_OK)) {
        if (rdcu_vapi_eject(&call) && (call.arg1 || call.arg2 || call.rsv)) {
            status = RDCU_E_BADARG;     /* before anything is flushed; arg2 carries the generation from here on */
        } else if (rdcu_vapi_eject(&call) &&
            (status = before_eject(c, &call, &generation, &reason)) != RDCU_E_OK) {
            told = reason;
        } else if ((mine = claim(c->vm)) == 0) {
            status = RDCU_E_BUSY;
        } else {
            status = RDCU_E_AWAY;
            /* A ring stays where it is: its pages are locked here, where they may page in. */
            ring = rdcu_vpart_ringed(&call) && call.buflen;
            if (ring) {
                first = (u32)(c->memory + buf) >> 12;
                pages = ((u32)(c->memory + buf + call.buflen - 1) >> 12) - first + 1;
                if (!rdcu_vmm_lin_lock(first, pages))
                    pages = 0;
                if (pages)
                    rdcu_vpart_ring(c->vm, call.buf, (u32)(c->memory + buf), call.buflen);
                else
                    status = RDCU_E_BADARG;
            } else if (call.buflen) {
                rdcu_vm_copy(data, c->memory + buf, call.buflen);
            }
            if ((!ring || pages) && current(mine) && runs(c->vm) && part && !rdcu_vpart_user(c->vm)) {      /* a core call holds nothing */
                status = RDCU_E_BUSY;
            } else if ((!ring || pages) && current(mine) && runs(c->vm)) {
                request.part = part;
                request.api = call;
                request.api.retlen = 0;
                if (rdcu_vapi_eject(&call))
                    request.api.arg2 = generation;
                request.caller.vm = c->vm;
                request.caller_gone = 0;
                status = RDCU_E_BUSY;       /* not run: the caller asks again */
                if (run(KIND_API, RDCU_DISK_MS)) {
                    status = request.status;
                    told = request.api.retlen;      /* a count or a value: some calls have no buffer */
                    wrote = rdcu_vapi_wrote(&call, told);
                    wrote = ring ? 0 : wrote < call.buflen ? wrote : call.buflen;
                    if (core && status == RDCU_E_SMALL)
                        wrote = 0;                          /* retlen is the size needed: nothing is written */
                    if (wrote && runs(c->vm))
                        rdcu_vm_copy(c->memory + buf, data, wrote);
                }
            }
            if (pages && !rdcu_vpart_ring_taken(c->vm))
                rdcu_vmm_lin_unlock(first, pages);
            if (!runs(c->vm))                   /* ended inside the call: told again */
                rdcu_vpart_vm_gone(c->vm);
            if (owner == mine)
                owner = 0;
        }
    }
    if (!runs(c->vm) || (rdcu_vapi_info(&call) && status != RDCU_E_OK))
        return;                             /* the DOS driver's kept answer stands */
    call.status = (unsigned short)status;
    (void)put(c, at + RDCU_REQ_STATUS, &call.status, sizeof(call.status));
    (void)put(c, at + RDCU_REQ_RETLEN, &told, sizeof(told));
}

/* The sectors of one INT 13h call, in pieces of the buffer. moved: how many
   are known done. Returns the BIOS status. */
static unsigned bios_transfer(const CALLER *c, unsigned disk, int write, u32 lba, u32 sectors, u32 linear,
                              u32 mine, u32 *moved)
{
    u32 piece, bytes, began = rdcv_ms(), limit = rdcu_clock_span(RDCU_DISK_MS), spent;
    unsigned status;

    while (sectors) {
        piece = sectors > DATA_SECTORS ? DATA_SECTORS : sectors;
        bytes = piece * SECTOR;
        if (rdcu_fwd_span(&c->limits, linear, bytes, write ? RDCU_FWD_IN : RDCU_FWD_OUT) != RDCU_E_OK)
            return BIOS_BOUNDARY;
        if (write)
            rdcu_vm_copy(data, c->memory + linear, bytes);
        if (!current(mine))
            return BIOS_BUSY;
        spent = rdcv_ms() - began;
        if (spent >= limit)
            return BIOS_GONE;
        request.disk = disk;
        request.write = write;
        request.lba = lba;
        request.sectors = piece;
#ifdef RDCU_TEST_HOLD
        if (!write)
            rdcu_probe_request(c->vm, c->memory, NULL, 0x04, 0, 0);
#endif
        if (!run(KIND_BIOS, limit - spent))
            return BIOS_GONE;
        status = request.status;
        if (status)
            return status;
        if (!runs(c->vm))
            return BIOS_GONE;
        if (!write) {
            rdcu_vm_copy(c->memory + linear, data, bytes);
            if (!current(mine))
                return BIOS_BUSY;
        }
        *moved += piece;
        linear += bytes;
        lba += piece;
        sectors -= piece;
    }
    return 0;
}

static void set_low(u32 *reg, u32 value)
{
    *reg = (*reg & 0xFFFF0000UL) | (value & 0xFFFF);
}

static void set_ah(u32 *client, unsigned status)
{
    client[CLIENT_EAX] = (client[CLIENT_EAX] & 0xFFFF00FFUL) | (u32)status << 8;
}

static void set_al(u32 *client, u32 value)
{
    client[CLIENT_EAX] = (client[CLIENT_EAX] & 0xFFFFFF00UL) | (value & 0xFF);
}

/* The answers of the resident INT 13h service (src/dos/rdcui13.inc) while DOS
   has the disk. CF set in *carry for an error. */
static void bios_disk(const CALLER *c, u32 *client, u32 mine, unsigned *carry)
{
    unsigned function = client[CLIENT_EAX] >> 8 & 0xFF, disk = client[CLIENT_EDX] & 7;
    unsigned drive = client[CLIENT_EDX] & 0xFF, status = 0, i;
    u32 cx = client[CLIENT_ECX], moved = 0, lba, heads, sectors, at;
    const RDHO_BIOS *row = NULL;
    u8 block[26];

    *carry = 1;
    if (!mine) {
        set_ah(client, BIOS_BUSY);
        return;
    }
    for (i = 0; i < offer->header.bios_count; ++i)
        if (rdcu_offered.bios[i].drive == drive)
            row = &rdcu_offered.bios[i];
    /* A BIOS disk DOS answered "not ready" has no row. */
    if (!row) {
        set_ah(client, BIOS_GONE);
        return;
    }
    heads = row->heads;
    sectors = row->sectors_per_track;
    at = rdcu_fwd_linear(client[CLIENT_DS] << 16 | (client[CLIENT_ESI] & 0xFFFF));
    switch (function) {
    case 0x01:
        status = bios_status[disk];
        break;
    case 0x02:
    case 0x03:
        if (!(cx & 0x3F) || !heads || !sectors) {
            status = BIOS_NOT_FOUND;
            break;
        }
        if ((cx & 0x3F) > sectors || (client[CLIENT_EDX] >> 8 & 0xFF) >= heads) {  /* no other place of the disk */
            status = BIOS_INVALID;
            break;
        }
        lba = ((cx >> 8 & 0xFF) | (cx & 0xC0) << 2) * heads + (client[CLIENT_EDX] >> 8 & 0xFF);
        lba = lba * sectors + (cx & 0x3F) - 1;
        status = bios_transfer(c, disk, function == 3, lba, client[CLIENT_EAX] & 0xFF,
                               rdcu_fwd_linear(client[CLIENT_ES] << 16 | (client[CLIENT_EBX] & 0xFFFF)),
                               mine, &moved);
        set_al(client, moved);
        break;
    case 0x42:
    case 0x43:
        if (!get(c, block, at, 1) || block[0] < 16 || !get(c, block, at, 16) ||
            rdcu_fwd_span(&c->limits, at, 16, RDCU_FWD_OUT) != RDCU_E_OK) {
            status = BIOS_INVALID;
            break;
        }
        if (get32(block + 4) == 0xFFFFFFFFUL) {     /* a flat buffer: not supported */
            status = BIOS_INVALID;
            break;
        }
        if (get32(block + 12))
            status = BIOS_NOT_FOUND;
        else
            status = bios_transfer(c, disk, function == 0x43, get32(block + 8),
                                   block[2] | (u32)block[3] << 8, rdcu_fwd_linear(get32(block + 4)),
                                   mine, &moved);
        block[2] = (u8)moved;
        block[3] = (u8)(moved >> 8);
        if (runs(c->vm))
            (void)put(c, at + 2, block + 2, 2);
        break;
    case 0x08:
        lba = (row->cylinders - 1) & 0x3FF;
        set_low(&client[CLIENT_ECX], (lba & 0xFF) << 8 | lba >> 2 & 0xC0 | sectors);
        set_low(&client[CLIENT_EDX], ((heads - 1) & 0xFF) << 8 | rdcu_vsto_bios_count());
        client[CLIENT_EBX] &= 0xFFFFFF00UL;
        set_al(client, 0);
        break;
    case 0x15:
        set_low(&client[CLIENT_ECX], row->capacity.low >> 16);
        set_low(&client[CLIENT_EDX], row->capacity.low);
        bios_status[disk] = 0;
        set_ah(client, 3);
        *carry = 0;
        return;
    case 0x41:
        if ((client[CLIENT_EBX] & 0xFFFF) != 0x55AA) {
            status = BIOS_INVALID;
            break;
        }
        set_low(&client[CLIENT_EBX], 0xAA55);
        set_low(&client[CLIENT_ECX], 1);
        bios_status[disk] = 0;
        set_ah(client, 0x21);
        *carry = 0;
        return;
    case 0x48:
        if (!get(c, block, at, 2) || (block[0] | (unsigned)block[1] << 8) < sizeof(block)) {
            status = BIOS_INVALID;
            break;
        }
        block[0] = sizeof(block);
        block[1] = block[2] = block[3] = 0;
        put32(block + 4, row->cylinders);
        put32(block + 8, heads);
        put32(block + 12, sectors);
        put32(block + 16, row->capacity.low);
        put32(block + 20, row->capacity.high);
        block[24] = 0;
        block[25] = SECTOR >> 8;
        if (!put(c, at, block, sizeof(block)))
            status = BIOS_INVALID;
        break;
    case 0x00:
    case 0x04:
    case 0x09:
    case 0x0C:
    case 0x0D:
    case 0x10:
    case 0x11:
    case 0x14:
    case 0x44:
    case 0x47:
        break;
    default:
        status = BIOS_INVALID;
        break;
    }
    bios_status[disk] = (u8)status;
    set_ah(client, status);
    *carry = status != 0;
}

static void bios_call(const CALLER *c, u32 *client)
{
    u32 flags = ((client[CLIENT_SS] & 0xFFFF) << 4) + ((client[CLIENT_ESP] + STACK_FLAGS) & 0xFFFF);
    u32 mine;
    unsigned carry;
    u8 low;

    /* Without the flags the call could not say that it failed. */
    if (rdcu_fwd_span(&c->limits, flags, 1, RDCU_FWD_OUT) != RDCU_E_OK)
        return;
    mine = claim(c->vm);
    bios_disk(c, client, mine, &carry);
    if (runs(c->vm) && get(c, &low, flags, 1)) {
        low = (u8)((low & ~1u) | carry);
        (void)put(c, flags, &low, 1);
    }
    if (mine && owner == mine)
        owner = 0;
}

/* Allocate_V86_Call_Back's procedure: the current VM and its client frame. The VM may
   end while the critical section is waited for, so it is looked at only inside it. */
int __cdecl rdcu_v86_call_c(RDCU_U32 vm, RDCU_U32 *client)
{
    CALLER c;
    u8 selector;
    int on;

    rdcu_vmm_begin_critical();
#ifdef RDCU_TEST_HOLD
    rdcu_probe_enter(vm);
#endif
    if (runs(vm)) {
        c.vm = vm;
        c.memory = (u8 *)((const volatile u32 *)vm)[CONTROL_HIGH_LINEAR];
        c.limits.resident_linear = resident_linear;
        c.limits.resident_bytes = resident_bytes;
        if (get(&c, &selector, ((client[CLIENT_SS] & 0xFFFF) << 4) +
                ((client[CLIENT_ESP] + STACK_SELECTOR) & 0xFFFF), 1)) {
            if (selector == RDCU_VDISK_DOS)
                dos_call(&c, client);
            else if (selector == RDCU_VDISK_BIOS)
                bios_call(&c, client);
            else if (selector == RDCU_VDISK_API)
                api_call(&c, client);
            else if (selector == RDCU_VDISK_CD)
                cd_call(&c, client);
        }
    }
    on = runs(vm);
#ifdef RDCU_TEST_HOLD
    rdcu_probe_end(vm, on);
#endif
    rdcu_vmm_end_critical();
    return on;
}
