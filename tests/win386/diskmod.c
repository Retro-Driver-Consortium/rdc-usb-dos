/* The forwarded disk requests of record 0010, sections 9 and 21: the VxD's
   request path, the block layer, its storage side, the start and the stop as
   the image links them, on stopmod.c's pinned helpers and fake controllers.
   The storage core's slots are fakes holding sticks in memory, and the caller
   is a VM whose memory only rdcu_vm_copy may touch. Every byte of a stick is
   held to a second copy that only the requests DOS was told are done change.
   The CD drives and their scenarios are in diskcd.h. */
#define DISK_MODEL
#define HEAP_DWORDS 40000
#include <setjmp.h>
/* The helpers' fake hands one block to every caller; the disk buffer has its own here. */
#define vmm_page_alloc helpers_page_alloc
#include "stopmod.c"
#undef vmm_page_alloc
#include "rdcumssc.h"
#include "rdcuvfwd.h"
/* rdcucpu.h's port functions are the fakes' here */
#define inb nv_unused_inb
#define inw nv_unused_inw
#define inl nv_unused_inl
#define outb nv_unused_outb
#define outw nv_unused_outw
#define outl nv_unused_outl
#include "rdcublk.h"
#undef inb
#undef inw
#undef inl
#undef outb
#undef outw
#undef outl
#undef memcpy
#undef memset
#undef memcmp
#include "rdcuvnvm.h"
const struct rdcu_vnvm_part *rdcu_vnvm;    /* rdcuvxfr.c's */
#include "rdcuvdsk.h"

#define SECTORS 4200UL
#define START 63UL
#define VOLUME 4000UL
#define RESIDENT 0x0C00U
#define CONTROL 0x0100U
#define V86_BYTES 0x10FFF0UL
#define PACKET 0x20000UL        /* the caller's, linear */
#define BUFFER 0x30000UL
#define KEY 0x0ABCDEF1UL
#define PORT 0x00080203UL       /* 01:00.2, root port 3 */
#define ROUTE 0x21UL            /* its hub's port 2, the disk on port 1 of the next */

int rdcu_slot_lost(int slot);
static int off_stack;        /* a case asks rdcu_slot_lost from outside */
/* DOS's tables: the one stick told back as a disk that may lack data */
static int told_lost(void);

/* asked from the test, not the driver's worker: the slot is read off its stack */
static int slot_lost(void)
{
    int was = off_stack, lost;
    off_stack = 1;
    lost = rdcu_slot_lost(0);
    off_stack = was;
    return lost;
}
static RDHO_LOST dos_lost;                  /* DOS's marks, which the driver writes back into */

typedef struct {
    unsigned char *image, *shadow;
    int present, ready_gen, syncs, sync_fails, write_fails, dirty;
    ULONG identity, commands, writes;
    u32 port, route;            /* where it is connected; port 0 not known */
    u32 delay, hang, arrives;
    int pull;                   /* sectors of the next write that arrive before it is pulled; -1 never */
} STICK;

static STICK sticks[2];
static unsigned char *v86[2];
static u32 control[2][2];
static u32 client[16];
static int critical, vm_gone, restless;
static u32 sync_ms = 20;
static void (*copy_hook)(void), (*critical_hook)(void);
static unsigned copies;
extern u32 crc32(u32 crc, const void *p, u32 n);
ULONG UsbScsiSlotCount, UsbScsiPollMs;

/* What the resident part holds, by the offsets of rdcublk.h. */
enum { CB_NUNITS = 0, CB_FIRST = 1, CB_NBIOS = 5, CB_DOSVER = 8, CB_SEG = 10, CB_LIN = 12, CB_UNITS = 212,
       CB_BYTES = 212 + 128 * 16, U_TYPE = 0, U_STATE = 1, U_DISK = 2, U_KEY = 4, U_LBA = 12, U_SECTORS = 16,
       U_SERIAL = 20, U_MEDIA = 24, U_PTYPE = 25, U_GEN = 26, U_BPB = 28, U_LABEL = 53 };

static unsigned char *resident_cb(void) { return v86[0] + RESIDENT * 16 + CONTROL; }
static unsigned char *unit(unsigned i) { return resident_cb() + CB_UNITS + i * 64; }

static u32 disk_buffer[RDCU_FWD_PAYLOAD_MAX / 4 + 1];
static int buffer_refused;
static unsigned buffers;

u32 __cdecl vmm_page_alloc(u32 pages, u32 align, u32 top, u32 flags, u32 *phys, u32 *at)
{
    if (flags != 0x09 || pages == 1)           /* a part's single page too */
        return helpers_page_alloc(pages, align, top, flags, phys, at);
    CHECK(pages * 4096 == RDCU_FWD_PAYLOAD_MAX && !align && !top);
    if (buffer_refused)
        return 0;
    ++buffers;
    disk_buffer[RDCU_FWD_PAYLOAD_MAX / 4] = 0x5AA5A55AUL;
    *phys = 0;
    *at = (u32)disk_buffer;
    return 0x0D15CUL;
}

u32 __cdecl rdcu_vmm_v86_callback(void *callback) { CHECK(callback); return 0xF0001234UL; }
void __cdecl rdcu_v86_call_thunk(void) {}
void __cdecl rdcu_vmm_begin_critical(void)
{
    void (*hook)(void) = critical_hook;

    ++critical;
    critical_hook = NULL;
    if (hook)
        hook();
}
void __cdecl rdcu_vmm_end_critical(void) { CHECK(critical-- > 0); }
static u32 locked_pages;
static int lock_refused;
int __cdecl rdcu_vmm_lin_lock(u32 page, u32 pages)
{
    CHECK(critical && !sync_held && !rdcv_on_work_stack() && page && pages);
    if (lock_refused)
        return 0;
    locked_pages += pages;
    return 1;
}
void __cdecl rdcu_vmm_lin_unlock(u32 page, u32 pages)
{
    CHECK(page && pages && locked_pages >= pages);
    locked_pages -= pages;
}
int __cdecl rdcu_vmm_dos_flush(void) { CHECK(!critical); return 0; }
int __cdecl rdcu_vmm_vm_valid(u32 vm) { CHECK(vm); return !vm_gone; }

static int in_vm(const void *p, u32 bytes)
{
    unsigned i;
    for (i = 0; i < 2; ++i)
        if ((const unsigned char *)p >= v86[i] && (const unsigned char *)p + bytes <= v86[i] + V86_BYTES)
            return 1;
    return 0;
}

void __cdecl rdcu_vm_copy(void *to, const void *from, u32 bytes)
{
    void (*hook)(void) = copy_hook;

    CHECK(critical && !sync_held && !rdcv_on_work_stack());
    CHECK(!bytes || in_vm(to, bytes) != in_vm(from, bytes));
    CHECK(!vm_gone);
    memcpy(to, from, bytes);
    ++copies;
    if (hook && bytes >= 512) {
        copy_hook = NULL;
        hook();
    }
}

static int wait_ms(u32 ms)
{
    return rdcu_exec_wait(NULL, 0, ms, &ctls[0].host->cancel) != RDCU_WAIT_CANCELLED;
}

static void put(unsigned char *p, u32 value, unsigned bytes)
{
    while (bytes--) {
        *p++ = (unsigned char)value;
        value >>= 8;
    }
}

static void far_call(unsigned vm, unsigned selector, u32 stack_words);
static unsigned dos(unsigned vm, unsigned command, unsigned which, u32 sector, unsigned count, u32 linear);
static void fill(unsigned vm, u32 linear, u32 bytes, unsigned seed);
static void told(unsigned vm, unsigned stick, u32 lba, unsigned count, u32 linear);
static int same_images(void);
static int all_bytes(unsigned vm, u32 linear, u32 bytes, unsigned value);
static void leave_windows(int safe);
static int runs_on;             /* the callback's answer: the far call returns */
static unsigned nested_status;
#include "diskcd.h"
void rdcu_cls_settings(void) { }

/* ---- the storage core's slots ---- */

/* rdcumssg.c's: the transport here ends each command inline, known done or not */
int MscExecuteWrite(SCSI_REQ *req, int *uncertain)
{
    *uncertain = 0;
    return UsbScsiExecute(req);
}

void UsbScsiInit(void) { UsbScsiSlotCount = CD_FIRST + CD_SLOTS; }
int UsbScsiSlotPresent(int slot) { return slot < CD_FIRST ? sticks[slot].present : cds[slot - CD_FIRST].present; }

void UsbScsiGetSlot(int slot, SCSI_SLOT_INFO *info)
{
    STICK *s = &sticks[slot];

    CHECK(rdcv_on_work_stack() || off_stack);
    memset(info, 0, sizeof(*info));
    if (slot >= CD_FIRST) {
        info->DevIndex = 0xFF;
        cd_slot(&cds[slot - CD_FIRST], info);
        return;
    }
    info->Present = info->MediaReady = (UCHAR)s->present;
    info->DevIndex = 0xFF;
    info->MediaGen = s->ready_gen;
    if (s->present) {
        info->LastLba = info->LastLbaLow = SECTORS - 1;
        info->BlockSize = 512;
        info->Identity = s->identity;
    }
}

int rdcu_stor_place(int slot, u32 generation, u32 *port, u32 *route)
{
    STICK *s = &sticks[slot];

    CHECK(rdcv_on_work_stack());
    if (slot >= CD_FIRST) {
        CDFAKE *drive = &cds[slot - CD_FIRST];
        *port = drive->port;
        *route = drive->route;
        return drive->present && (u32)drive->gen == generation && drive->port;
    }
    *port = s->port;
    *route = s->route;
    return s->present && (u32)s->ready_gen == generation && s->port;
}

static u32 hang_until;          /* a hang's end, on the time itself */

BOOLEAN UsbScsiExecute(SCSI_REQ *r)
{
    STICK *s = &sticks[r->Target % CD_FIRST];
    u32 lba = (u32)r->Cdb[2] << 24 | (u32)r->Cdb[3] << 16 | (u32)r->Cdb[4] << 8 | r->Cdb[5];
    u32 count = (u32)r->Cdb[7] << 8 | r->Cdb[8];
    u32 hang = s->hang;
    int write = r->Cdb[0] == 0x2A;

    if (r->Target >= CD_FIRST) {
        cd_execute(&cds[r->Target - CD_FIRST], r);
        return TRUE;
    }
    CHECK(rdcv_on_work_stack() && !in_vm(r->Data, 1) && r->DataLength == count * 512);
    CHECK(lba + count <= SECTORS && count && count <= 128);
    ++s->commands;
    r->SrbStatus = SRBST_NO_DEVICE;
    if (!s->present)
        return TRUE;
    if (hang || s->delay) {
        if (hang_until) {
            while ((s32)(fake_us - hang_until) < 0 && wait_ms(1))
                ;
            r->SrbStatus = SRBST_TIMEOUT;
            return TRUE;
        }
        if (!wait_ms(hang ? hang : s->delay) || hang) {
            r->SrbStatus = SRBST_TIMEOUT;
            return TRUE;
        }
    }
    if (write && s->write_fails) {
        r->SrbStatus = SRBST_ERROR;
        if (s->write_fails == 2) {      /* NOT READY, 3Ah: medium not present */
            memset(r->Sense, 0, 18);
            r->Sense[0] = 0x70;
            r->Sense[2] = 2;
            r->Sense[7] = 10;
            r->Sense[12] = 0x3A;
            r->SenseLength = 18;
            r->SrbStatus |= SRBST_AUTOSENSE_VALID;
        }
        return TRUE;
    }
    if (write && s->pull >= 0) {
        memcpy(s->image + lba * 512, r->Data, s->pull * 512);
        s->dirty = 1;
        s->present = 0;
        return TRUE;
    }
    if (write) {
        ++s->writes;
        s->dirty = 1;
        memcpy(s->image + lba * 512, r->Data, r->DataLength);
    } else {
        memcpy(r->Data, s->image + lba * 512, r->DataLength);
    }
    r->Transferred = r->DataLength;
    r->SrbStatus = SRBST_SUCCESS;
    return TRUE;
}

int UsbScsiSync(int slot)
{
    CHECK(rdcv_on_work_stack() && !rdcu_stop_pending() && ctls[0].step == 1 && !ctls[0].host->cancel);
    CHECK(!block.result.v86_entry.segment);
    ++sticks[slot].syncs;
    sticks[slot].dirty = 0;         /* after a failure too: the driver's own mark of it is what is tested */
    return wait_ms(sync_ms) && !sticks[slot].sync_fails ? USB_OK : USB_ERR_IO;
}

int UsbScsiRemovalSync(int slot) { return UsbScsiSync(slot); }

/* writes not flushed are lost with the stick that is served no more */
int UsbScsiTakeLost(int slot, int leaving)
{
    int lost;
    if (slot >= CD_FIRST) return 0;
    lost = leaving && sticks[slot].dirty;
    if (leaving) sticks[slot].dirty = 0;
    return lost;
}

int RdcuMsSlotUnflushed(int slot) { return slot < CD_FIRST && sticks[slot].dirty; }

void RdcuClCbService(void)
{
    unsigned i;

    CHECK(!rdcu_stop_pending());
    ++services;
    if (restless && !(services % 50))
        ++sticks[1].ready_gen;                          /* a reader's slot that keeps telling of changes */
    for (i = 0; i < 2; ++i)
        if (sticks[i].arrives && (s32)(rdcv_ms() - sticks[i].arrives) >= 0) {
            sticks[i].arrives = 0;
            sticks[i].present = 1;
            ++sticks[i].ready_gen;
        }
    cd_arrivals();
}

/* the class helpers' services the slot layer's own reach */
extern void rdcv_log(const char *line);
BOOLEAN RdcuClLogLine(const char *line) { rdcv_log(line); return TRUE; }
ULONG RdcuClClockMs(void) { return rdcv_ms(); }
/* the parts' way into DOS memory (rdcuvmm.asm): no System VM here */
RDCU_UPTR __cdecl rdcu_vmm_dos_base(void) { return (RDCU_UPTR)-1; }

/* ---- the sticks and what DOS knows of the first ---- */

static void make_stick(unsigned i, u32 identity, u32 serial)
{
    STICK *s = &sticks[i];
    unsigned char *b;
    u32 n;

    s->image = malloc(SECTORS * 512);
    s->shadow = malloc(SECTORS * 512);
    for (n = 0; n < SECTORS * 512; ++n)
        s->image[n] = (unsigned char)(n * 7 + (n >> 9) * 13 + serial);
    memset(s->image, 0, 512);
    b = s->image + 446;
    b[4] = 6;
    put(b + 8, START, 4);
    put(b + 12, VOLUME, 4);
    put(s->image + 510, 0xAA55, 2);
    b = s->image + START * 512;
    memset(b, 0, 512);
    b[0] = 0xEB;
    put(b + 11, 512, 2);
    b[13] = 4;
    b[14] = 1;
    b[16] = 2;
    put(b + 17, 512, 2);
    put(b + 19, VOLUME, 2);
    b[21] = 0xF8;
    b[22] = 4;
    put(b + 24, 63, 2);
    put(b + 26, 255, 2);
    put(b + 28, START, 4);
    b[38] = 0x29;
    put(b + 39, serial, 4);
    memcpy(b + 43, "DOSDISK    ", 11);
    put(b + 510, 0xAA55, 2);
    memcpy(s->shadow, s->image, SECTORS * 512);
    s->identity = identity;
    s->port = i ? PORT + 1 : PORT;
    s->route = ROUTE;
    s->pull = -1;
    s->delay = 3;
}

/* The first stick as the DOS driver's unit 0, let go at 1605h; unit 1 empty. */
static void make_dos(void)
{
    unsigned char *c, *u, *b = sticks[0].image + START * 512;
    RDHO_UNIT *row = &rdcu_offered.units[0];

    v86[0] = calloc(1, V86_BYTES);
    v86[1] = calloc(1, V86_BYTES);
    control[0][1] = (u32)v86[0];
    control[1][1] = (u32)v86[1];
    c = resident_cb();
    c[CB_NUNITS] = 2;
    c[CB_FIRST] = 3;
    c[CB_NBIOS] = 2;
    put(c + CB_DOSVER, 0x0616, 2);
    put(c + CB_SEG, RESIDENT, 2);
    put(c + CB_LIN, RESIDENT * 16 + CONTROL, 4);
    u = unit(0);
    u[U_TYPE] = 2;
    u[U_STATE] = 2;
    u[U_DISK] = 0xFF;
    put(u + U_KEY, KEY, 4);
    put(u + U_LBA, START, 4);
    put(u + U_SECTORS, VOLUME, 4);
    memcpy(u + U_SERIAL, b + 39, 4);
    u[U_MEDIA] = 0xF8;
    u[U_PTYPE] = 6;
    u[U_GEN] = 6;
    memcpy(u + U_BPB, b + 11, 25);
    memcpy(u + U_LABEL, b + 43, 11);
    unit(1)[U_TYPE] = 2;
    unit(1)[U_DISK] = 0xFF;
    block.resident_segment = RESIDENT;
    block.resident_bytes = 0x4000;
    block.header.unit_count = 2;
    row->letter = 3;
    row->type = 2;
    row->state = 1;
    row->key = KEY;
    row->start.low = START;
    row->sectors = VOLUME;
    row->media_generation = 5;
    row->crc = crc32(0, sticks[0].image, 512);
    row->port = PORT;
    row->route = ROUTE;
    rdcu_offered.units[1].letter = 4;
    rdcu_offered.units[1].type = 2;
}

/* The BIOS's disk 81h, the same stick, in place of the letter. */
static void make_bios(void)
{
    RDHO_BIOS *row = &rdcu_offered.bios[0];

    rdcu_offered.units[0].state = 0;
    block.header.bios_count = 1;
    row->drive = 0x81;
    row->state = RDHO_BIOS_SERVED;
    row->cylinders = 5;
    row->heads = 16;
    row->sectors_per_track = 63;
    row->key = KEY;
    row->capacity.low = SECTORS;
    row->crc = rdcu_offered.units[0].crc;
    row->port = PORT;
    row->route = ROUTE;
    /* mounted[0]: DOS has the volume as a drive of its own */
    resident_cb()[6] = 1;
    resident_cb()[84] = 0x81;
    put(resident_cb() + 88, START, 4);
}

/* a first sector of its own, as a disk signature gives */
static void sign(unsigned i, u32 signature)
{
    put(sticks[i].image + 440, signature, 4);
    memcpy(sticks[i].shadow, sticks[i].image, 512);
}

/* ---- the resident stubs ---- */

static void far_call(unsigned vm, unsigned selector, u32 stack_words)
{
    int depth = critical;

    client[13] = 0x5000;                                /* SS:SP */
    client[12] = 0xDEAD0000UL | (0x1000 - 6 - stack_words * 2);
    put(v86[vm] + 0x50000UL + 0x1000 - 6 - stack_words * 2 + 4, selector, 2);
    runs_on = rdcu_v86_call_c((u32)control[vm], client);
    CHECK(critical == depth && !sync_held && !rdcv_on_work_stack());
}

/* Strategy: the packet at PACKET, completed when this returns. */
static unsigned dos(unsigned vm, unsigned command, unsigned which, u32 sector, unsigned count, u32 linear)
{
    unsigned char *p = v86[vm] + PACKET;

    memset(p, 0x77, 40);
    p[0] = 30;
    p[1] = (unsigned char)which;
    p[2] = (unsigned char)command;
    put(p + 3, 0, 2);
    put(p + 0x0E, (linear & 15) | (linear >> 4) << 16, 4);
    put(p + 0x12, count, 2);
    put(p + 0x14, sector > 0xFFFE ? 0xFFFF : sector, 2);
    put(p + 0x1A, sector, 4);
    if (!block.result.v86_entry.segment) {
        put(p + 3, 0x8102, 2);                          /* the closed answer */
    } else {
        client[14] = 0xBAD00000UL | (PACKET >> 4);
        client[4] = 0xBAD00000UL;
        far_call(vm, RDCU_VDISK_DOS, 1);
    }
    CHECK(p[30] == 0x77 && p[39] == 0x77 && p[0] == 30 && p[2] == command);
    return p[3] | (unsigned)p[4] << 8;
}

static unsigned packet_count(void) { return v86[0][PACKET + 0x12] | (unsigned)v86[0][PACKET + 0x13] << 8; }

static void fill(unsigned vm, u32 linear, u32 bytes, unsigned seed)
{
    u32 i;
    for (i = 0; i < bytes; ++i)
        v86[vm][linear + i] = (unsigned char)(i * 11 + (i >> 8) * 3 + seed);
}

/* what DOS was told is written */
static void told(unsigned vm, unsigned stick, u32 lba, unsigned count, u32 linear)
{
    memcpy(sticks[stick].shadow + lba * 512, v86[vm] + linear, count * 512UL);
}

static int same_images(void)
{
    unsigned i;
    for (i = 0; i < 2; ++i)
        if (sticks[i].image && memcmp(sticks[i].image, sticks[i].shadow, SECTORS * 512))
            return 0;
    return 1;
}

static int all_bytes(unsigned vm, u32 linear, u32 bytes, unsigned value)
{
    while (bytes--)
        if (v86[vm][linear + bytes] != value)
            return 0;
    return 1;
}

static u32 edd_segment = PACKET >> 4;
static unsigned bios(unsigned function, unsigned al, unsigned cx, unsigned dh, u32 linear)
{
    unsigned char *flags = v86[0] + 0x51000UL - 2;

    put(flags, 0x7246, 2);                              /* CF clear, IF and others set */
    client[7] = 0x55550000UL | function << 8 | al;
    client[6] = 0x66660000UL | cx;
    client[5] = 0x77770000UL | dh << 8 | 0x81;
    client[4] = 0x88880000UL | (linear & 15);
    client[14] = linear >> 4;
    if (linear >= 0x100000UL) {                         /* the high memory area */
        client[14] = 0xFFFF;
        client[4] = 0x88880000UL | (linear - 0xFFFF0UL);
    }
    client[15] = edd_segment;
    client[1] = 0x99990000UL;
    far_call(0, RDCU_VDISK_BIOS, 3);
    CHECK((client[7] >> 16) == 0x5555 && (client[6] >> 16) == 0x6666 && (client[5] >> 16) == 0x7777 &&
          (client[4] >> 16) == 0x8888);
    CHECK((flags[0] & ~1U) == 0x46 && flags[1] == 0x72);
    CHECK((flags[0] & 1U) == (function != 0x15 && function != 0x41 ? (client[7] >> 8 & 0xFF) != 0 :
                              (client[7] >> 8 & 0xFF) == 1));
    return client[7] >> 8 & 0xFF;
}

#include "diskapi.h"

/* ---- the scenarios ---- */

static void reads_and_writes(void)
{
    static const struct { u32 sector; unsigned count; u32 linear; } moves[] = {
        { 0, 1, BUFFER }, { 1, 128, BUFFER }, { VOLUME - 1, 1, BUFFER + 7 }, { 100, 33, BUFFER + 0x1235 },
        { 200, 128, 0x100000UL - 0x3010 },      /* across 1 MB into the HMA */
        { 5, 0, BUFFER }
    };
    unsigned i;

    CHECK(unit(0)[U_STATE] == 1 && unit(0)[U_DISK] == 0 && unit(0)[U_GEN] == 5);
    CHECK(!(unit(1)[U_STATE] & 1));                     /* one letter for its one volume */
    CHECK(dos(0, 1, 0, 0, 0, 0) == 0x0100 && v86[0][PACKET + 0x0E] == 1);
    /* the BPB DOS gets is the resident one */
    CHECK(dos(0, 2, 0, 0, 0, 0) == 0x0100);
    i = v86[0][PACKET + 0x12] | (unsigned)v86[0][PACKET + 0x13] << 8;
    CHECK(v86[0][PACKET + 0x14] == (RESIDENT & 0xFF) && v86[0][PACKET + 0x15] == RESIDENT >> 8);
    CHECK(!memcmp(v86[0] + RESIDENT * 16 + i, sticks[0].image + START * 512 + 11, 25));
    for (i = 0; i < sizeof(moves) / sizeof(moves[0]); ++i) {
        u32 bytes = moves[i].count * 512UL, lba = START + moves[i].sector;
        unsigned vm = i & 1;

        memset(v86[vm] + moves[i].linear - 16, 0xEE, bytes + 32);
        CHECK(dos(vm, 4, 0, moves[i].sector, moves[i].count, moves[i].linear) == 0x0100);
        CHECK(!memcmp(v86[vm] + moves[i].linear, sticks[0].image + lba * 512, bytes));
        CHECK(all_bytes(vm, moves[i].linear - 16, 16, 0xEE) && all_bytes(vm, moves[i].linear + bytes, 16, 0xEE));
        fill(vm, moves[i].linear, bytes, i);
        CHECK(dos(vm, 8 + (i & 1), 0, moves[i].sector, moves[i].count, moves[i].linear) == 0x0100);
        told(vm, 0, lba, moves[i].count, moves[i].linear);
        CHECK(same_images());
        CHECK(!memcmp(v86[vm] + moves[i].linear, sticks[0].image + lba * 512, bytes));
    }
}

static void refusals(void)
{
    unsigned char *p = v86[0] + PACKET;
    unsigned n = sticks[0].commands;

    memset(v86[0] + BUFFER, 0xEE, 0x20000UL);
    CHECK(dos(0, 4, 0, 0, 129, BUFFER) == 0x810C && packet_count() == 0);
    CHECK(dos(0, 4, 0, 0, 8, RESIDENT * 16 + 0x4000 - 1) == 0x810C && packet_count() == 0);
    CHECK(dos(0, 4, 0, 0, 128, 0x10FFF0UL - 0xFFFF) == 0x810C);
    CHECK(dos(0, 4, 0, VOLUME, 1, BUFFER) == 0x8108 && packet_count() == 0);
    CHECK(dos(0, 4, 0, VOLUME - 1, 2, BUFFER) == 0x8108);
    CHECK(dos(0, 4, 0, 0x12345678UL, 1, BUFFER) == 0x8108);
    CHECK(dos(0, 8, 2, 0, 1, BUFFER) == 0x8101);
    CHECK(dos(0, 4, 1, 0, 1, BUFFER) == 0x8102 && packet_count() == 0);
    CHECK(dos(0, 3, 0, 0, 1, BUFFER) == 0x8103);
    CHECK(sticks[0].commands == n && all_bytes(0, BUFFER, 0x20000UL, 0xEE) && same_images());
    /* a short packet, and the generic IOCTLs */
    memset(p, 0, 40);
    p[0] = 0x15;
    p[2] = 4;
    client[14] = PACKET >> 4;
    client[4] = 0;
    far_call(0, RDCU_VDISK_DOS, 1);
    CHECK(p[3] == 0x0C && p[4] == 0x81);
    p[0] = 0x17;
    p[2] = 0x13;
    p[0x0D] = 8;
    p[0x0E] = 0x66;
    put(p + 0x13, BUFFER << 12, 4);
    far_call(0, RDCU_VDISK_DOS, 1);
    CHECK(p[3] == 0 && p[4] == 1 && !memcmp(v86[0] + BUFFER + 6, "DOSDISK    ", 11) &&
          v86[0][BUFFER + 25] == 0xEE);
    p[0x0E] = 0x41;
    far_call(0, RDCU_VDISK_DOS, 1);
    CHECK(p[3] == 3 && p[4] == 0x81);
    /* a packet is read and answered by its own length */
    p = v86[0] + V86_BYTES - 13;
    memset(p, 0, 13);
    p[0] = 13;
    p[2] = 0x0D;
    client[14] = 0xFFFF;
    client[4] = V86_BYTES - 13 - 0xFFFF0UL;
    far_call(0, RDCU_VDISK_DOS, 1);
    CHECK(p[3] == 0 && p[4] == 1);
    p[0] = 14;
    p[3] = p[4] = 0x77;
    far_call(0, RDCU_VDISK_DOS, 1);
    CHECK(p[3] == 0x77 && p[4] == 0x77);
    /* nor one in the driver's own memory */
    p = v86[0] + RESIDENT * 16 + 0x3000;
    memset(p, 0, 32);
    p[0] = 30;
    p[2] = 8;
    put(p + 0x0E, BUFFER << 12, 4);
    p[0x12] = 1;
    client[14] = RESIDENT;
    client[4] = 0x3000;
    far_call(0, RDCU_VDISK_DOS, 1);
    CHECK(!p[3] && !p[4] && !sticks[0].writes);
    CHECK(same_images());
}

/* another volume under the stick's identity, or one that comes later */
static void changed_medium(void)
{
    unsigned i;

    CHECK((unit(0)[U_STATE] & 3) == 3);
    fill(0, BUFFER, 512, 9);
    for (i = 0; i < 4; ++i)
        CHECK(dos(0, 8, 0, 10, 1, BUFFER) == 0x810F && packet_count() == 0);
    CHECK(!sticks[0].writes && same_images());
    CHECK(dos(0, 1, 0, 0, 0, 0) == 0x0100 && v86[0][PACKET + 0x0E] == 0xFF);
    CHECK(dos(0, 2, 0, 0, 0, 0) == 0x0100);
    CHECK(dos(0, 8, 0, 10, 1, BUFFER) == 0x0100);
    told(0, 0, START + 10, 1, BUFFER);
    CHECK(same_images());
}

static void pulled(void)
{
    u32 before = fake_us;

    sticks[0].pull = 5;
    fill(0, BUFFER, 0x4000, 3);
    CHECK(dos(0, 8, 0, 300, 32, BUFFER) & 0x8000);
    CHECK(packet_count() == 0 && fake_us - before < 1000000UL);
    memset(v86[0] + BUFFER, 0xEE, 1024);
    CHECK(dos(0, 4, 0, 300, 1, BUFFER) == 0x8102 && all_bytes(0, BUFFER, 1024, 0xEE));
    fake_run_ms(50);
    CHECK(unit(0)[U_DISK] == 0xFF && !(unit(0)[U_STATE] & 1));
    /* back: what DOS kept of it is not written unseen */
    sticks[0].pull = -1;
    sticks[0].arrives = rdcv_ms() + 1;
    fake_run_ms(200);
    CHECK((unit(0)[U_STATE] & 3) == 3 && unit(0)[U_DISK] == 0);
    CHECK(dos(0, 8, 0, 300, 32, BUFFER) == 0x810F);
}

static void hung(void)
{
    u32 before = fake_us;

    /* The storage core's own time-out ends a write as an error, sent once. */
    sticks[0].hang = 45000;
    fill(0, BUFFER, 512, 1);
    before = sticks[0].commands;
    CHECK(dos(0, 8, 0, 20, 1, BUFFER) == 0x810A && packet_count() == 0 && sticks[0].commands == before + 1);
    /* One that outlasts the request's limit is given up. */
    sticks[0].hang = 90000;
    before = fake_us;
    CHECK(dos(0, 8, 0, 20, 1, BUFFER) == 0x810A && packet_count() == 0);
    CHECK(fake_us - before >= RDCU_DISK_MS * 1000UL && fake_us - before < (RDCU_DISK_MS + 1000) * 1000UL);
    /* the buffer is still the abandoned command's */
    before = fake_us;
    CHECK(dos(0, 4, 0, 21, 1, BUFFER) == 0x8102 && fake_us - before < 1000UL);
    sticks[0].hang = 0;
    fake_run_ms(60000);
    CHECK(sticks[0].commands && !sticks[0].writes && same_images());
    before = sticks[0].commands;
    CHECK(dos(0, 4, 0, 21, 1, BUFFER) == 0x0100 && sticks[0].commands == before + 1);
    CHECK(!memcmp(v86[0] + BUFFER, sticks[0].image + (START + 21) * 512, 512));
    /* A read is tried again after a time-out, but not once it was given up. */
    sticks[0].hang = 45000;
    before = sticks[0].commands;
    CHECK(dos(0, 4, 0, 21, 1, BUFFER) == 0x810B && sticks[0].commands == before + 2);
    fake_run_ms(60000);
    CHECK(sticks[0].commands == before + 2);
    sticks[0].hang = 0;
}

static void end_vm_later(void) { if (sticks[0].commands) vm_gone = 1; }
static void end_vm_now(void) { vm_gone = 1; }
static void stop_vm_now(void) { control[0][0] = 0x10; }
static jmp_buf lost_call;
static void lose_call(void) { longjmp(lost_call, 1); }

static void vm_ends(void)
{
    /* It ends while its read is on the stick: nothing reaches it. */
    memset(v86[0] + BUFFER, 0xEE, 1024);
    sticks[0].delay = 10;
    fake_irq_hook = end_vm_later;
    sticks[0].commands = 0;
    (void)dos(0, 4, 0, 40, 2, BUFFER);
    fake_irq_hook = NULL;
    CHECK(vm_gone && sticks[0].commands && all_bytes(0, BUFFER, 1024, 0xEE));
    CHECK(!v86[0][PACKET + 3] && !v86[0][PACKET + 4] && !runs_on);
    vm_gone = 0;
    /* while the critical section is waited for: gone, or its first phase of ending */
    copies = 0;
    critical_hook = end_vm_now;
    (void)dos(0, 4, 0, 40, 2, BUFFER);
    CHECK(!copies && !runs_on);
    vm_gone = 0;
    critical_hook = stop_vm_now;
    (void)dos(0, 4, 0, 40, 2, BUFFER);
    CHECK(!copies && !runs_on);
    control[0][0] = 0;
    /* in the page fault of its copy, and the call never comes back */
    if (!setjmp(lost_call)) {
        copy_hook = lose_call;
        (void)dos(0, 8, 0, 40, 2, BUFFER);
        CHECK(!"the call came back");
    }
    critical = 0;                                       /* VMM's to release */
    CHECK(dos(1, 4, 0, 40, 2, BUFFER) == 0x8102 && runs_on);
    rdcu_vdisk_vm_gone((u32)control[1]);
    CHECK(dos(1, 4, 0, 40, 2, BUFFER) == 0x8102);
    rdcu_vdisk_vm_gone((u32)control[0]);
    CHECK(dos(1, 4, 0, 40, 2, BUFFER) == 0x0100);
    CHECK(!memcmp(v86[1] + BUFFER, sticks[0].image + (START + 40) * 512, 1024));
}

static void nested_write(void)
{
    u32 saved[16];
    unsigned char packet[40];

    memcpy(saved, client, sizeof(saved));
    memcpy(packet, v86[0] + PACKET, sizeof(packet));
    fill(1, BUFFER, 512, 200);
    nested_status = dos(1, 8, 0, 500, 1, BUFFER);
    if (nested_status == 0x0100)
        told(1, 0, START + 500, 1, BUFFER);
    memcpy(client, saved, sizeof(saved));
    memcpy(v86[0] + PACKET, packet, sizeof(packet));
}

/* A second call while the first is held in a page fault of its copy: the buffer is
   the first's, and the second is told so. */
static void nested(void)
{
    fill(0, BUFFER, 1024, 50);
    copy_hook = nested_write;
    CHECK(dos(0, 8, 0, 600, 2, BUFFER) == 0x0100);
    told(0, 0, START + 600, 2, BUFFER);
    CHECK(nested_status == 0x8102 && same_images());
    copy_hook = nested_write;
    CHECK(dos(0, 4, 0, 600, 2, BUFFER) == 0x0100 && nested_status == 0x8102);
    CHECK(!memcmp(v86[0] + BUFFER, sticks[0].image + (START + 600) * 512, 1024) && same_images());
    nested_write();
    CHECK(nested_status == 0x0100 && same_images());
}

static void bios_calls(void)
{
    unsigned char *p = v86[0] + PACKET;
    u32 lba = (2UL * 16 + 3) * 63 + 9;

    CHECK(!(unit(0)[U_STATE] & 1) && !(unit(1)[U_STATE] & 1));      /* DOS has the volume as its own drive */
    CHECK(bios(0x02, 5, 2 << 8 | 10, 3, BUFFER + 3) == 0 && (client[7] & 0xFF) == 5);
    CHECK(!memcmp(v86[0] + BUFFER + 3, sticks[0].image + lba * 512, 5 * 512));
    fill(0, BUFFER, 3 * 512, 70);
    CHECK(bios(0x03, 3, 2 << 8 | 10, 3, BUFFER) == 0 && (client[7] & 0xFF) == 3);
    told(0, 0, lba, 3, BUFFER);
    CHECK(same_images());
    CHECK(bios(0x02, 1, 0, 0, BUFFER) == 4 && bios(0x01, 0, 0, 0, 0) == 4);
    CHECK(bios(0x00, 0, 0, 0, 0) == 0 && bios(0x01, 0, 0, 0, 0) == 0 && bios(0x05, 0, 0, 0, 0) == 1);
    /* a head or a sector past the row's geometry (record 0051, section 4.4): refused, no
       other place of the disk read or written; its last ones served */
    CHECK(bios(0x03, 1, 1, 16, BUFFER) == 1 && same_images());
    CHECK(bios(0x02, 1, 1, 255, BUFFER) == 1);
    CHECK(bios(0x02, 1, 1 << 8 | 63, 15, BUFFER) == 0 &&
          !memcmp(v86[0] + BUFFER, sticks[0].image + (2 * 16 * 63 - 1) * 512UL, 512));
    rdcu_offered.bios[0].sectors_per_track = 17;
    CHECK(bios(0x03, 1, 18, 0, BUFFER) == 1 && same_images());
    CHECK(bios(0x02, 1, 17, 0, BUFFER) == 0 && !memcmp(v86[0] + BUFFER, sticks[0].image + 16 * 512UL, 512));
    rdcu_offered.bios[0].sectors_per_track = 63;
    /* the high memory area, which a virtual machine reaches by FFFFh (section 4.8) */
    CHECK(bios(0x02, 1, 10, 3, 0x100000UL) == 0 && !memcmp(v86[0] + 0x100000UL, sticks[0].image + (3 * 63 + 9) * 512UL, 512));
    CHECK(bios(0x02, 1, 10, 3, 0x10FDF0UL) == 0 && bios(0x02, 1, 10, 3, 0x10FDF1UL) == 9);
    /* 200 sectors: two pieces of the buffer */
    memset(p, 0, 16);
    p[0] = 16;
    put(p + 2, 200, 2);
    put(p + 4, BUFFER << 12, 4);
    put(p + 8, 1000, 4);
    fill(0, BUFFER, 200 * 512UL, 90);
    CHECK(bios(0x43, 0, 0, 0, 0) == 0 && packet_count() != 1 && p[2] == 200);
    told(0, 0, 1000, 200, BUFFER);
    CHECK(same_images());
    memset(v86[0] + BUFFER, 0xEE, 201 * 512UL);
    CHECK(bios(0x42, 0, 0, 0, 0) == 0 && !memcmp(v86[0] + BUFFER, sticks[0].image + 1000 * 512UL, 200 * 512UL));
    CHECK(all_bytes(0, BUFFER + 200 * 512UL, 512, 0xEE));
    put(p + 8, SECTORS - 1, 4);
    put(p + 2, 2, 2);
    CHECK(bios(0x43, 0, 0, 0, 0) == 4 && p[2] == 0 && same_images());
    put(p + 12, 1, 4);
    CHECK(bios(0x43, 0, 0, 0, 0) == 4 && same_images());
    CHECK(bios(0x08, 0, 0, 0, 0) == 0 && (client[6] & 0xFFFF) == (4 << 8 | 63) && (client[5] & 0xFFFF) == (15 << 8 | 2));
    CHECK(bios(0x15, 0, 0, 0, 0) == 3 && (client[5] & 0xFFFF) == SECTORS && !(client[6] & 0xFFFF));
    put(p, 26, 2);
    CHECK(bios(0x48, 0, 0, 0, 0) == 0 && p[4] == 5 && p[8] == 16 && p[12] == 63 && p[25] == 2);
    CHECK((p[16] | (u32)p[17] << 8) == SECTORS);
    /* an EDD packet too short, and one in the driver's own memory */
    p[0] = 15;
    p[1] = 0;
    CHECK(bios(0x43, 0, 0, 0, 0) == 1 && same_images());
    p = v86[0] + RESIDENT * 16 + 0x3000;
    memset(p, 0, 32);
    p[0] = 26;
    edd_segment = RESIDENT + 0x300;
    CHECK(bios(0x48, 0, 0, 0, 0) == 1 && p[4] == 0);
    p[2] = 1;
    put(p + 4, BUFFER << 12, 4);
    CHECK(bios(0x42, 0, 0, 0, 0) == 1);
    edd_segment = PACKET >> 4;
    p = v86[0] + PACKET;
    /* gone: "not ready" from then on, also for the same stick */
    sticks[0].present = 0;
    fill(0, BUFFER, 512, 1);
    CHECK(bios(0x03, 1, 1, 0, BUFFER) == 0x80 && (client[7] & 0xFF) == 0);
    sticks[0].arrives = rdcv_ms() + 1;
    fake_run_ms(100);
    CHECK(sticks[0].present && bios(0x03, 1, 1, 0, BUFFER) == 0x80 && same_images());
}

static void leave_windows(int safe)
{
    unsigned i;

    CHECK(disk_buffer[RDCU_FWD_PAYLOAD_MAX / 4] == 0x5AA5A55AUL);
    rdcu_poll_exit();
    CHECK(!block.result.v86_entry.segment && !block.result.v86_entry.offset);
    CHECK(block.result.phase == RDHO_EXIT);
    CHECK(block.result.terminal == (safe ? RDHO_EXIT_SAFE : RDHO_EXIT_RETAIN));
    for (i = 0; i < 2; ++i)
        CHECK(!(unit(i)[U_STATE] & 1) && unit(i)[U_DISK] == 0xFF);
    /* A resident stub that still had the address is answered, and nothing moves. */
    client[14] = PACKET >> 4;
    client[4] = 0;
    memset(v86[0] + PACKET, 0, 32);
    v86[0][PACKET] = 30;
    v86[0][PACKET + 2] = 8;
    v86[0][PACKET + 0x12] = 1;
    i = sticks[0].writes;
    far_call(0, RDCU_VDISK_DOS, 1);
    CHECK(v86[0][PACKET + 3] == 2 && v86[0][PACKET + 4] == 0x81 && sticks[0].writes == i);
    /* nor is anything written into the driver for a call that was inside */
    memset(v86[0] + RESIDENT * 16 + 0x3000, 0, 32);
    v86[0][RESIDENT * 16 + 0x3000] = 30;
    v86[0][RESIDENT * 16 + 0x3002] = 8;
    client[14] = RESIDENT;
    client[4] = 0x3000;
    far_call(0, RDCU_VDISK_DOS, 1);
    CHECK(!v86[0][RESIDENT * 16 + 0x3003] && !v86[0][RESIDENT * 16 + 0x3004]);
}

static int told_lost(void)
{
    unsigned i, n = 0;
    for (i = 0; i < RDHO_LOST_MAX; i++)
        if (dos_lost.marks[i].ssize) {
            if (dos_lost.marks[i].key != sticks[0].identity || dos_lost.marks[i].ssize != 512 || dos_lost.marks[i].last != SECTORS - 1) return 0;
            ++n;
        }
    return dos_lost.word == RDHO_LOST_KNOWN && n == 1;
}

/* record 0046, section 9.8: the place of a disk DOS did not serve over UAS */
static void uas_hold(void)
{
    RDHO_UNIT *unit0 = &rdcu_offered.units[0];
    RDHO_BIOS *disk = &rdcu_offered.bios[0];
    RDHO_CD *drive = &rdcu_offered.cds[0];

    CHECK(rdcu_vsto_hold_bot(PORT, ROUTE));
    CHECK(!rdcu_vsto_hold_bot(PORT + 1, ROUTE) && !rdcu_vsto_hold_bot(PORT, ROUTE + 1));
    unit0->transport = RDHO_UNIT_UAS;
    CHECK(!rdcu_vsto_hold_bot(PORT, ROUTE));
    unit0->transport = 0;
    unit0->type = 1;                    /* a fixed disk's volume */
    CHECK(rdcu_vsto_hold_bot(PORT, ROUTE));
    unit0->type = 2;
    unit0->port = unit0->route = 0;     /* DOS could not place it */
    CHECK(rdcu_vsto_hold_bot(PORT + 1, ROUTE));
    unit0->port = PORT;
    unit0->route = ROUTE;
    unit0->state = 0;                   /* no disk in the unit */
    CHECK(!rdcu_vsto_hold_bot(PORT, ROUTE));
    block.header.bios_count = 1;
    disk->state = RDHO_BIOS_SERVED;
    disk->port = PORT;
    disk->route = ROUTE;
    CHECK(rdcu_vsto_hold_bot(PORT, ROUTE) && !rdcu_vsto_hold_bot(PORT + 1, ROUTE) &&
          !rdcu_vsto_hold_bot(PORT, ROUTE + 1));
    disk->state = RDHO_BIOS_SERVED | RDHO_BIOS_UAS;
    CHECK(!rdcu_vsto_hold_bot(PORT, ROUTE));
    block.header.bios_count = 0;
    drive->present = 1;
    drive->port = PORT;
    drive->route = ROUTE;
    CHECK(rdcu_vsto_hold_bot(PORT, ROUTE) && !rdcu_vsto_hold_bot(PORT + 1, ROUTE) &&
          !rdcu_vsto_hold_bot(PORT, ROUTE + 1));
    drive->transport = RDHO_UNIT_UAS;
    CHECK(!rdcu_vsto_hold_bot(PORT, ROUTE));
}

/* ---- a dock's NVMe disk, DOS's unit 0 in place of the stick (rdcuvnvm.h) ---- */
static struct blkdev nv_disk;
static unsigned char *nv_image;
static u32 nv_at, nv_in, nv_stops, nv_flushes, nv_reads;

static int nv_rw(struct blkdev *d, u64 lba, u32 cnt, void *buf, int write)
{
    u32 at = (u32)lba, i;
    (void)d;
    for (i = 0; i < cnt * 512UL; i++)
        if (write) nv_image[at * 512UL + i] = ((unsigned char *)buf)[i];
        else ((unsigned char *)buf)[i] = nv_image[at * 512UL + i];
    if (!write) nv_reads++;
    return 0;
}
static int nv_flush(struct blkdev *d) { (void)d; nv_flushes++; return 0; }
static int nv_ready(struct blkdev *d) { (void)d; return 1; }
static struct blkops nv_ops = { nv_rw, nv_flush, nv_ready };
static void nv_prepare(const volatile RDHO_BLOCK *b) { (void)b; }
static void nv_service(void)
{
    if (nv_in || rdcv_ms() < nv_at) return;
    CHECK(blk_register(&nv_disk) >= 0);
    nv_in = 1;
    rdcu_vsto_nvme(&nv_disk, 0);
}
static int nv_busy(void) { return !nv_in; }
static struct blkdev *nv_get(unsigned i) { return i == 0 && nv_in ? &nv_disk : NULL; }
static int nv_stop(void) { nv_stops++; return 1; }
static void nv_fence(void) {}
static const struct rdcu_vnvm_part nv_part = { nv_prepare, nv_service, nv_busy, nv_get, nv_stop, nv_fence };

/* other: another disk than DOS had */
static void nvme_disk(int other)
{
    nv_image = malloc(SECTORS * 512);
    memcpy(nv_image, sticks[0].image, SECTORS * 512);
    nv_disk.ops = &nv_ops;
    nv_disk.kind = DK_NVME;
    nv_disk.key = other ? KEY + 1 : KEY;
    nv_disk.sectors = SECTORS;
    nv_disk.ssize = 512;
    nv_disk.maxxfer = 128;
    nv_disk.removable = nv_disk.present = 1;
    /* later than the settling time: a disk still starting is waited for */
    nv_at = rdcv_ms() + RDCU_SETTLE_MS + 500;
    rdcu_offered.units[0].port = rdcu_offered.units[0].route = 0;     /* an NVMe disk has no place */
    rdcu_vnvm = &nv_part;
    fake_run_ms(2 * RDCU_SETTLE_MS + 2000);
    CHECK(nv_in);
    if (!other) {
        CHECK(unit(0)[U_STATE] == 1 && unit(0)[U_GEN] == 5 && !(unit(1)[U_STATE] & 1));
        CHECK(dos(0, 4, 0, 9, 1, BUFFER) == 0x0100 && !memcmp(v86[0] + BUFFER, nv_image + (START + 9) * 512, 512));
    } else {
        /* unit 0's disk did not come; this one has a letter as a changed disk */
        CHECK((unit(0)[U_STATE] & 1) + (unit(1)[U_STATE] & 1) == 1);
        CHECK((unit(0)[U_STATE] | unit(1)[U_STATE]) & 2);
    }
    leave_windows(1);
    CHECK(nv_stops == 1 && nv_flushes >= 1);
}

static void core_failure(void)
{
    rdcu_stop_request(RDCU_E_FAILED);
}

int main(int argc, char **argv)
{
    int safe = 1;

    mode = argc > 1 ? argv[1] : "reads-and-writes";
    make_stick(0, KEY, is("changed") ? 0x22222222UL : 0x11111111UL);
    make_dos();
    if (is("changed"))
        put(unit(0) + U_SERIAL, 0x11111111UL, 4);
    if (is("bios") || is("bios-twin") || is("bios-moved") || is("bios-other"))
        make_bios();
    if (is("no-place"))
        rdcu_offered.units[0].port = sticks[0].port = 0;
    if (is("moved") || is("bios-moved"))
        sticks[0].route = 0x22;                         /* the same hub's next port */
    if (is("bios-other"))
        sticks[0].identity = 0x05555555UL;              /* another disk in the same socket */
    if (is("likeness"))
        sign(0, 0x12345678UL);
    if (is("equal-rows")) {
        rdcu_offered.units[1] = rdcu_offered.units[0];
        rdcu_offered.units[1].letter = 4;
    }
    if (!strncmp(mode, "cd-", 3)) {
        make_cds(is("cd-units") ? 2 : 1);
        if (!is("cd-beside-a-disk"))
            rdcu_offered.units[0].state = 0;
    }
    rdcu_lost_told = &dos_lost;
    if (is("handed") || is("handed-twin")) {
        rdcu_offered.lost.marks[0].key = rdcu_offered.units[0].key;
        rdcu_offered.lost.marks[0].key2 = rdcu_offered.units[0].key2;
        rdcu_offered.lost.marks[0].last = SECTORS - 1;
        rdcu_offered.lost.marks[0].ssize = 512;
    }
    prepare();
    if (is("no-buffer")) {
        /* The disks stay off, and the entry is never offered. */
        buffer_refused = 1;
        CHECK(!rdcu_vdisk_prepare(&block, resident_cb(), RESIDENT * 16 + CONTROL));
        rdcu_run_open();
        rdcu_vdisk_open();
        CHECK(!block.result.v86_entry.segment && !block.result.v86_entry.offset);
        return 0;
    }
    CHECK(rdcu_vdisk_prepare(&block, resident_cb(), RESIDENT * 16 + CONTROL));
    CHECK(!block.result.v86_entry.segment && unit(0)[U_STATE] == 2 && buffers == 1);
    rdcu_vdisk_open();
    CHECK(!block.result.v86_entry.segment);             /* not before Running */
    rdcu_run_open();
    rdcu_vdisk_open();
    CHECK(block.result.v86_entry.segment == 0xF000 && block.result.v86_entry.offset == 0x1234);
    if (!strncmp(mode, "api-", 4)) {
        if (is("api-tree")) tree_scenario();
        else api_scenario();
        return 0;
    }
    if (!strncmp(mode, "cd-", 3)) {
        cd_scenario();
        return 0;
    }
    if (is("uas-hold")) {
        uas_hold();
        return 0;
    }
    if (is("missed")) {
        u32 before = fake_us;
        CHECK(unit(0)[U_STATE] == 1);
        CHECK(dos(0, 4, 0, 0, 1, BUFFER) == 0x8102);
        CHECK(fake_us - before >= 2000000UL && fake_us - before < 3000000UL);
        CHECK(unit(0)[U_STATE] == 2);
        sticks[0].arrives = rdcv_ms() + 1;
        fake_run_ms(300);
        CHECK((unit(0)[U_STATE] & 3) == 3 && dos(0, 8, 0, 0, 1, BUFFER) == 0x810F && same_images());
        leave_windows(1);
        return 0;
    }
    if (is("restless") || is("restless-missed")) {
        /* A reader's slot that never settles: the disk back at its place is served at
           once, and one that is not is waited for no longer than the limit. */
        u32 before = fake_us;
        int back = is("restless");
        restless = 1;
        if (back)
            sticks[0].arrives = rdcv_ms() + 100;
        fill(0, BUFFER, 512, 1);
        CHECK(dos(0, 8, 0, 0, 1, BUFFER) == (back ? 0x0100 : 0x8102));
        if (back) {
            told(0, 0, START, 1, BUFFER);
            CHECK(fake_us - before < 1000000UL && unit(0)[U_STATE] == 1);
        } else {
            CHECK(fake_us - before >= 14000000UL && fake_us - before < 16000000UL && (unit(0)[U_STATE] & 3) == 2);
        }
        CHECK(same_images());
        restless = 0;
        leave_windows(1);
        return 0;
    }
    if (is("moved") || is("bios-moved") || is("no-place") || is("equal-rows") || is("unread") || is("likeness") ||
        is("bios-other")) {
        /* DOS's disk by every byte of it, where DOS did not have it, where that is not
           known, where two letters have one record, or its first sector not read; or in
           its socket a disk of the same make and volume, or of another identity. */
        u32 before = fake_us;
        unsigned answer = is("unread") ? 0x8102 : 0x810F;
        sticks[0].arrives = rdcv_ms() + 100;
        sticks[0].hang = is("unread") ? 1000 : 0;
        fill(0, BUFFER, 512, 1);
        if (is("bios-moved") || is("bios-other"))
            CHECK(bios(0x03, 1, 1, 0, BUFFER) == 0x80 && bios(0x03, 1, 1, 0, BUFFER) == 0x80);
        else
            CHECK(dos(0, 8, 0, 9, 1, BUFFER) == answer && dos(0, 8, 0, 9, 1, BUFFER) == answer);
        CHECK(fake_us - before < 12000000UL && !sticks[0].writes && same_images());
        if (is("equal-rows"))
            CHECK(dos(0, 8, 1, 9, 1, BUFFER) == 0x8102 && !sticks[0].writes);
        sticks[0].hang = 0;
        leave_windows(1);
        return 0;
    }
    if (is("other-first") || is("likeness-first")) {
        /* A stick DOS never had comes first: the letter waits for its own. */
        make_stick(1, is("other-first") ? 0x05555555UL : KEY, 0x33333333UL);
        if (is("likeness-first"))
            sign(1, 0x12345678UL);                      /* the same make, no serial number */
        sticks[1].arrives = rdcv_ms() + 100;
        sticks[0].arrives = rdcv_ms() + 700;
        CHECK(dos(0, 4, 0, 9, 1, BUFFER) == 0x0100 && sticks[0].ready_gen && rdcv_ms() < 1500);
        fake_run_ms(100);
        CHECK(!memcmp(v86[0] + BUFFER, sticks[0].image + (START + 9) * 512, 512));
        CHECK(unit(0)[U_STATE] == 1 && (unit(1)[U_STATE] & 3) == 3);
        leave_windows(1);
        CHECK(sticks[0].syncs == 1 && sticks[1].syncs == 1);
        return 0;
    }
    if (is("handed-twin")) {
        /* A like disk comes first: DOS's own still hears what the offer said. */
        make_stick(1, KEY, 0x11111111UL);
        sticks[1].arrives = rdcv_ms() + 200;
        sticks[0].arrives = rdcv_ms() + 1700;
        fill(0, BUFFER, 512, 1);
        CHECK(dos(0, 8, 0, 9, 1, BUFFER) == 0x0100);
        leave_windows(1);
        CHECK(slot_lost());
        return 0;
    }
    if (is("twins") || is("bios-twin")) {
        /* A copy of DOS's disk by every byte, on another port, comes 1.5 s before it.
           The write that waited from the start is made on DOS's disk alone. */
        make_stick(1, KEY, 0x11111111UL);
        sticks[1].arrives = rdcv_ms() + 200;
        sticks[0].arrives = rdcv_ms() + 1700;
        fill(0, BUFFER, 512, 1);
        if (is("bios-twin")) {
            CHECK(bios(0x03, 1, 2, 0, BUFFER) == 0);
            told(0, 0, 1, 1, BUFFER);
        } else {
            CHECK(dos(0, 8, 0, 9, 1, BUFFER) == 0x0100);
            told(0, 0, START + 9, 1, BUFFER);
            fake_run_ms(100);
            CHECK(unit(0)[U_STATE] == 1 && (unit(1)[U_STATE] & 3) == 3);
        }
        CHECK(sticks[0].writes == 1 && !sticks[1].writes && same_images());
        leave_windows(1);
        return 0;
    }
    if (is("nvme") || is("nvme-other")) {
        nvme_disk(is("nvme-other"));
        return 0;
    }
    sticks[0].arrives = rdcv_ms() + 200;
    fake_run_ms(3000);
    CHECK(ctls[0].step == 1 && sticks[0].present);
    if (is("late-twin")) {
        /* One that comes once the letter has its disk changes nothing. */
        make_stick(1, KEY, 0x11111111UL);
        sticks[1].arrives = rdcv_ms() + 1;
        fake_run_ms(300);
        fill(0, BUFFER, 512, 1);
        CHECK(unit(0)[U_STATE] == 1 && dos(0, 8, 0, 9, 1, BUFFER) == 0x0100);
        told(0, 0, START + 9, 1, BUFFER);
        CHECK((unit(1)[U_STATE] & 3) == 3 && same_images());
    } else if (is("gone-at-the-stop")) {
        fill(0, BUFFER, 512, 1);
        CHECK(dos(0, 8, 0, 1, 1, BUFFER) == 0x0100);
        sticks[0].present = 0;                          /* no pass has seen it */
        leave_windows(1);
        CHECK(!sticks[0].syncs);
        CHECK(told_lost());                             /* section 4.55: DOS hears of it */
        return 0;
    } else if (is("reads-and-writes")) {
        reads_and_writes();
    } else if (is("refusals")) {
        refusals();
    } else if (is("changed")) {
        changed_medium();
    } else if (is("pulled")) {
        pulled();
    } else if (is("hung")) {
        hung();
    } else if (is("vm-ends")) {
        vm_ends();
    } else if (is("nested")) {
        nested();
    } else if (is("bios")) {
        bios_calls();
    } else if (is("flush-fails")) {
        fill(0, BUFFER, 512, 1);
        CHECK(dos(0, 8, 0, 1, 1, BUFFER) == 0x0100);
        sticks[0].sync_fails = 1;
        safe = 0;
    } else if (is("write-lost")) {
        /* A write DOS was told failed is kept until made again, or until told. */
        fill(0, BUFFER, 512, 1);
        CHECK(!slot_lost());
        sticks[0].write_fails = 1;
        CHECK(dos(0, 8, 0, 1, 1, BUFFER) == 0x810A);
        sticks[0].write_fails = 0;
        CHECK(slot_lost() && !slot_lost());
        sticks[0].write_fails = 1;
        CHECK(dos(0, 8, 0, 1, 1, BUFFER) == 0x810A);
        sticks[0].write_fails = 0;
        CHECK(dos(0, 8, 0, 1, 1, BUFFER) == 0x0100);
        CHECK(!slot_lost());
        /* a write met by "no medium": the disk loses its letter, the drive still there */
        sticks[0].write_fails = 2;
        CHECK(dos(0, 8, 0, 1, 1, BUFFER) & 0x8000);
        fake_run_ms(2000);
        CHECK(unit(0)[U_DISK] == 0xFF);
        off_stack = 1;
        sticks[0].identity ^= 1;        /* another drive in the slot, with no medium's disk */
        CHECK(!slot_lost());
        sticks[0].identity ^= 1;
        off_stack = 0;
        leave_windows(safe);
        /* told back though the disk has no letter */
        CHECK(told_lost());
        off_stack = 1;
        CHECK(slot_lost());
        return 0;
    } else if (is("write-dropped")) {
        /* A write given up before it is begun: the driver is at one that hangs. */
        fill(0, BUFFER, 512, 1);
        sticks[0].hang = 90000;
        CHECK(dos(0, 8, 0, 20, 1, BUFFER) == 0x810A);
        sticks[0].hang = 0;
        CHECK(dos(0, 8, 0, 40, 1, BUFFER) & 0x8000);    /* never begun */
        fake_run_ms(60000);
        fill(0, BUFFER, 512, 1);
        CHECK(dos(0, 8, 0, 20, 1, BUFFER) == 0x0100);   /* the hung one made again */
        CHECK(slot_lost());
        fill(0, BUFFER, 512, 1);
        CHECK(dos(0, 8, 0, 40, 1, BUFFER) == 0x0100 && !slot_lost());
        leave_windows(safe);
        return 0;
    } else if (is("handed")) {
        /* DOS's offer said the disk may lack data: kept here, and told back. */
        fill(0, BUFFER, 512, 1);
        CHECK(dos(0, 8, 0, 1, 1, BUFFER) == 0x0100);
        leave_windows(safe);
        CHECK(told_lost());
        CHECK(slot_lost());
        return 0;
    } else if (is("stop-after-hung")) {
        /* The command given up ends first, then the cache is written. */
        sticks[0].hang = 90000;
        CHECK(dos(0, 8, 0, 20, 1, BUFFER) == 0x810A);
        sticks[0].hang = 0;
        fake_run_ms(20000);
    } else if (is("one-limit")) {
        /* A command given up that ends late in the stop leaves the caches the rest of the 30 s,
           not 30 more. */
        u32 before;
        sticks[0].hang = 80000;
        CHECK(dos(0, 8, 0, 20, 1, BUFFER) == 0x810A);
        sticks[0].hang = 0;
        fake_run_ms(2000);
        sync_ms = 25000;
        before = fake_us;
        leave_windows(0);
        CHECK(sticks[0].syncs == 1 && fake_us - before < (RDCU_FLUSH_MS + RDCU_STOP_MS + 1000) * 1000UL);
        return 0;
    } else if (is("late-flush")) {
        /* No time stamp counter: a command given up ends just inside the 30 s, over which the
           clock caught up a timer period. The caches are still written. */
        hang_until = fake_us + 1000000000UL;
        sticks[0].hang = 1;
        CHECK(dos(0, 8, 0, 20, 1, BUFFER) == 0x810A);
        sticks[0].hang = 0;
        behind(1000000);
        hang_until = fake_us + RDCU_FLUSH_MS * 1000 - 35000;
        leave_windows(1);
        CHECK(sticks[0].syncs == 1 && fake_us - hang_until < 1000000UL);
        return 0;
    } else if (is("core-dies")) {
        sticks[0].delay = 200;
        copy_hook = core_failure;
        fill(0, BUFFER, 512, 1);
        CHECK(dos(0, 8, 0, 1, 1, BUFFER) & 0x8000);
        CHECK(packet_count() == 0 && block.result.terminal == RDHO_EXIT_RETAIN);
        CHECK(!block.result.v86_entry.segment && unit(0)[U_STATE] == 2 && unit(0)[U_DISK] == 0xFF);
        CHECK(dos(0, 4, 0, 1, 1, BUFFER) == 0x8102);
        return 0;
    } else {
        CHECK(!"no such scenario");
    }
    leave_windows(safe);
    CHECK(sticks[0].syncs == 1 && critical == 0);
    /* record 0002, section 4.55: a flush that failed outside a removal is kept for the next one,
       and DOS is told; a disk that lacks nothing is told as that */
    if (is("flush-fails")) CHECK(told_lost() && slot_lost() &&
                                 !slot_lost());
    if (is("reads-and-writes")) CHECK(dos_lost.word == RDHO_LOST_KNOWN && !dos_lost.marks[0].ssize && !dos_lost.unnamed[0]);
    return 0;
}
