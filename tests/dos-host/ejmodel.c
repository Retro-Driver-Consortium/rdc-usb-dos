/* ejmodel.c - a USB storage device stopped for its removal (src/dos/rdcuej.c;
   design record 0002, sections 4.25 and 4.29; design record 0012, section 6,
   step 4): the two passes over the device's logical units and the answer of
   each failure.

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with Open Watcom 2 and run by scripts\build.ps1 -Target
   src; a failure stops the build.

   The storage core is this file's: eight slots, each with the device it
   belongs to, whether it is present and ejected, and what its next
   SYNCHRONIZE CACHE answers (which sense data the core takes as a flush that
   failed is its own rule, rdc-usb-function-drivers' record 0004, section 13, held
   by its host tests; here a failed one is USB_ERR_IO, or USB_ERR_NODEV for a
   device gone during the command); every call is written down in order, so that a
   case can check that no unit was stopped before every unit had flushed. The
   real UsbScsiRemove (rdcumsco.c at the class pin) flushes again, then allows
   the removal and, for a device that reports a removable medium, stops and
   ejects it, before it marks the slot; so does this one, each of the two
   commands answering as the core's rule leaves it: USB_OK when the device
   accepted it or, a disk, refused it as not supported; USB_ERR_IO when the
   removal ends there, the slot flushed and not marked.

   Also the flush of one disk before the controllers stop (src/dos/rdcufl.c;
   record 0002, section 4.28): the stop's bound asked before each disk, so that
   after a flush that outlasted the bound (here, a first disk whose SYNCHRONIZE
   CACHE sets the fence while it runs) the next disk is passed over with no
   command, as blk_flush_all, which calls every disk's flush in turn (blkmodel),
   goes on to it. */
/* as the test build's: the failure paths' hook of rdcuej.c with it */
#define RDCU_TEST_BUILD
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "rdcuhost.h"
#include "rdcumssc.h"

typedef unsigned long u32;

static unsigned checks, failures;

ULONG UsbScsiSlotCount = SCSI_MAX_SLOTS;

static struct {
    int dev;                    /* the device's index, -1 an empty slot */
    int ejected;
    int sync[4];                /* the answers of its next flushes, USB_OK after them */
    int nsync;
    int rmb;                    /* the device reports a removable medium */
    int allow, loej;            /* the answers of the removal's two commands */
} sl[SCSI_MAX_SLOTS];

static int bios[SCSI_MAX_SLOTS];  /* the slot's disk serves a BIOS disk */
static char calls[512];         /* "S3 R3 S3 A3 L3 W " ...: sync, remove, allow removal, stop and eject, the block layer's look */
static int watched;

static void note(char what, int slot)
{
    char x[8];
    sprintf(x, slot >= 0 ? "%c%d " : "%c ", what, slot);
    strcat(calls, x);
}

void UsbScsiGetSlot(int Slot, SCSI_SLOT_INFO *Info)
{
    memset(Info, 0, sizeof(*Info));
    Info->DevIndex = 0xFF;
    if (sl[Slot].dev >= 0) {
        Info->Present = (UCHAR)!sl[Slot].ejected;
        Info->DevIndex = (UCHAR)sl[Slot].dev;
    }
}

static int fenced;              /* rdcu_stop_fenced's answer */
static int fence_in;            /* a slot whose SYNCHRONIZE CACHE outlasts the bound: -1 none */

u32 rdcu_stop_fenced(void)
{
    return (u32)fenced;
}

int UsbScsiSlotPresent(int Slot)
{
    return sl[Slot].dev >= 0 && !sl[Slot].ejected;
}

int UsbScsiSync(int Slot)
{
    note('S', Slot);
    if (Slot == fence_in) {
        fenced = 1;             /* the bound passed while the command ran: it timed out */
        return USB_ERR_IO;
    }
    if (sl[Slot].dev < 0) return USB_ERR_NODEV;
    if (sl[Slot].ejected) return USB_OK;
    if (sl[Slot].nsync < 4 && sl[Slot].sync[sl[Slot].nsync] != USB_OK) return sl[Slot].sync[sl[Slot].nsync++];
    sl[Slot].nsync++;
    return USB_OK;
}

int UsbScsiRemovalSync(int Slot)
{
    return UsbScsiSync(Slot);
}

int UsbScsiRemove(int Slot)
{
    int st;
    note('R', Slot);
    if (sl[Slot].dev < 0) return USB_ERR_NODEV;
    if (sl[Slot].ejected) return USB_OK;
    st = UsbScsiSync(Slot);
    if (st != USB_OK) return st;
    note('A', Slot);
    if (sl[Slot].allow != USB_OK) return sl[Slot].allow;
    if (sl[Slot].rmb) {
        note('L', Slot);
        if (sl[Slot].loej != USB_OK) return sl[Slot].loej;
    }
    sl[Slot].ejected = 1;
    return USB_OK;
}

void rdcu_stor_watch(void)
{
    note('W', -1);
    watched++;
}

int rdcu_slot_bios(int slot)
{
    return bios[slot];
}

static int lost[SCSI_MAX_SLOTS];  /* the slot's disk may lack data (rdcublk.c's memory, under test in blkmodel) */

static u32 said;                /* told by the last answer (rdculost.c) */
static int written[SCSI_MAX_SLOTS], spent[SCSI_MAX_SLOTS];

int rdcu_slot_lost(int slot)
{
    int was = lost[slot];
    lost[slot] = 0;
    if (was) {
        said |= 1UL << slot;
        spent[slot] = 1;
        written[slot] = 0;
    }
    return was;
}

int rdcu_slot_spent(int slot) { return spent[slot] && !written[slot]; }

void blk_lost_heard(void) { said = 0; }

void blk_lost_unheard(void)
{
    int i;
    for (i = 0; i < SCSI_MAX_SLOTS; i++)
        if (said & (1UL << i)) lost[i] = 1;
    said = 0;
}

static u32 told;                /* the slots whose loss the answer told (rdcubm.c) */
static int failed_slot;
void rdcu_slot_failed(int slot)
{
    failed_slot = slot;
    lost[slot] = 1;
}
void rdcu_slot_told(void)
{
    told |= 1UL << failed_slot;
    if (lost[failed_slot]) said |= 1UL << failed_slot;
    lost[failed_slot] = 0;
}

void kprintf(const char *fmt, ...)
{
    (void)fmt;
}

/* the test build's hold (RdcUsbTestSyncFail's s): written down as H and the seconds */
void OsSleepMs(ULONG Ms)
{
    char x[16];
    sprintf(x, "H%lu ", Ms / 1000UL);
    strcat(calls, x);
}

/* the device's place in the table, and the core's worker pass: where the case says so, the
   device is seen gone, or another in its place (written down as I) */
static u32 gen_now;             /* rdcu_dev_gen's answer */
static int pass_gen;            /* its answer from the pass on; -1: the same */

u32 rdcu_dev_gen(u32 dev)
{
    (void)dev;
    return gen_now;
}

void UsbWorkerIteration(void)
{
    note('I', -1);
    if (pass_gen >= 0) gen_now = (u32)pass_gen;
}

/* the list of stopped devices (rdcustop.c, under test in stoplistmodel.c): whether
   it has room, and the slots it was given */
#define RDCU_STOP_KEEP 1
#define RDCU_STOR_FULL (-64)    /* rdcuho.h */
static int list_full;
static u32 listed;

static int rdcu_stopped_room(u32 mask)
{
    (void)mask;
    return !list_full;
}

static int rdcu_stopped_add(int slot)
{
    listed |= 1UL << slot;
    return 1;
}

#include "rdcuej.c"
#include "rdcufl.c"

static void reset(void)
{
    int i;
    memset(sl, 0, sizeof(sl));
    memset(bios, 0, sizeof(bios));
    memset(lost, 0, sizeof(lost));
    memset(spent, 0, sizeof(spent));
    memset(written, 0, sizeof(written));
    said = 0;
    for (i = 0; i < SCSI_MAX_SLOTS; i++) sl[i].dev = -1;
    fenced = 0;
    fence_in = -1;
    memset(&fl, 0, sizeof(fl));
    calls[0] = 0;
    watched = 0;
    rdcu_ej_syncfail = 0;
    ej_steps = 0;
    gen_now = 7;
    list_full = 0;
    listed = 0;
    told = 0;
    pass_gen = -1;
}

static void expect(const char *name, int got, int want, const char *trace)
{
    checks++;
    if (got != want || strcmp(calls, trace) != 0) {
        failures++;
        printf("ejmodel: FAIL %s: answered %d (expected %d), calls \"%s\" (expected \"%s\")\n", name, got, want, calls,
               trace);
    }
}

static void state(const char *name, int ok)
{
    checks++;
    if (!ok) {
        failures++;
        printf("ejmodel: FAIL %s\n", name);
    }
}

int main(void)
{
    int r;

    reset();
    sl[2].dev = 5;
    r = rdcu_stor_eject(5);
    expect("one logical unit", r, USB_OK, "S2 R2 S2 A2 W ");
    state("one logical unit: ejected", sl[2].ejected == 1);

    reset();
    sl[1].dev = 4; sl[3].dev = 4; sl[0].dev = 7;
    r = rdcu_stor_eject(4);
    expect("two logical units: both flushed before either is stopped", r, USB_OK, "S1 S3 R1 S1 A1 R3 S3 A3 W ");
    state("two logical units: the other device's slot left alone", sl[0].ejected == 0 && sl[1].ejected && sl[3].ejected);
    state("two logical units: both listed as stopped", listed == 0x0A);

    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    list_full = 1;
    r = rdcu_stor_eject(4);
    expect("the stopped list full: flushed, none stopped", r, RDCU_STOR_FULL, "S1 S3 ");
    state("the stopped list full: none ejected or listed", !sl[1].ejected && !sl[3].ejected && !listed);

    reset();
    sl[0].dev = 7;
    r = rdcu_stor_eject(4);
    expect("no slot of the device: not a storage device", r, USB_ERR_PARAM, "");

    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    sl[3].sync[0] = USB_ERR_IO;
    r = rdcu_stor_eject(4);
    expect("a flush fails in the first pass: nothing stopped", r, USB_ERR_IO, "S1 S3 ");
    state("a flush fails in the first pass: both units as they were", !sl[1].ejected && !sl[3].ejected && watched == 0);
    state("a flush fails in the first pass: told of that unit alone", told == 0x08);
    r = rdcu_stor_eject(4);
    state("a flush fails in the first pass: the next removal made, nothing told", r == USB_OK && told == 0x08);

    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    sl[3].sync[1] = USB_ERR_IO;
    r = rdcu_stor_eject(4);
    expect("the second unit's eject fails: the first stopped, the block layer told", r, USB_ERR_IO, "S1 S3 R1 S1 A1 R3 S3 W ");
    state("the second unit's eject fails: the first ejected, the second not", sl[1].ejected && !sl[3].ejected);
    state("the second unit's eject fails: told of that unit alone", told == 0x08);
    r = rdcu_stor_eject(4);
    expect("then again: the rest finished, the stopped unit answers at once", r, USB_OK,
           "S1 S3 R1 S1 A1 R3 S3 W S1 S3 R1 R3 S3 A3 W ");

    reset();
    sl[6].dev = 2;
    sl[6].sync[0] = USB_ERR_NODEV;
    r = rdcu_stor_eject(2);
    expect("the device gone during the call", r, USB_ERR_NODEV, "S6 ");
    state("the device gone during the call: nothing told", !told && !lost[6]);

    reset();
    sl[4].dev = 3;
    sl[4].ejected = 1;
    r = rdcu_stor_eject(3);
    expect("a device already stopped: done at once", r, USB_OK, "S4 R4 W ");

    reset();
    sl[1].dev = 4; sl[5].dev = 4;
    bios[5] = 1;
    r = rdcu_stor_eject(4);
    expect("two logical units, the second serving a BIOS disk: refused whole, nothing flushed", r, USB_ERR_BUSY, "");
    state("a BIOS-served sibling: neither unit stopped", !sl[1].ejected && !sl[5].ejected && watched == 0);

    reset();
    sl[1].dev = 4; sl[5].dev = 3;
    bios[5] = 1;
    r = rdcu_stor_eject(4);
    expect("another device's slot serving a BIOS disk: this device stopped", r, USB_OK, "S1 R1 S1 A1 W ");

    /* record 0002, section 4.55: data that may have been lost before this removal */
    reset();
    sl[2].dev = 5;
    lost[2] = 1;
    r = rdcu_stor_eject(5);
    expect("lost data: nothing sent or stopped, a failed flush's answer", r, USB_ERR_IO, "");
    state("lost data: the unit as it was", !sl[2].ejected && watched == 0 && !listed);
    r = rdcu_stor_eject(5);
    expect("lost data: told once, the next removal made", r, USB_OK, "S2 R2 S2 A2 W ");

    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    lost[1] = lost[3] = 1;
    r = rdcu_stor_eject(4);
    expect("lost data on both units: told together", r, USB_ERR_IO, "");
    r = rdcu_stor_eject(4);
    expect("lost data on both units: the next removal made", r, USB_OK, "S1 S3 R1 S1 A1 R3 S3 A3 W ");

    reset();
    sl[2].dev = 5;
    sl[2].sync[0] = USB_ERR_IO;
    lost[2] = 1;
    r = rdcu_stor_eject(5);
    expect("lost data, then a failed flush: the loss told first", r, USB_ERR_IO, "");
    r = rdcu_stor_eject(5);
    expect("lost data, then a failed flush: not told again, the removal made", r, USB_OK, "S2 S2 R2 S2 A2 W ");

    reset();
    sl[2].dev = 5;
    sl[2].sync[0] = USB_ERR_IO;
    lost[2] = 1;
    r = rdcu_stor_eject(5);
    written[2] = 1;
    r = rdcu_stor_eject(5);
    expect("lost data told, then written to, and the flush fails: told of the new data", r, USB_ERR_IO, "S2 ");
    r = rdcu_stor_eject(5);
    expect("and then the removal", r, USB_OK, "S2 S2 R2 S2 A2 W ");

    reset();
    sl[1].dev = 4; sl[5].dev = 4;
    bios[5] = 1; lost[1] = 1;
    r = rdcu_stor_eject(4);
    state("lost data: kept where the removal is refused for a BIOS disk", r == USB_ERR_BUSY && lost[1]);

    reset();
    sl[2].dev = 5;
    lost[2] = 1;
    r = rdcu_stor_remove(5);
    expect("remove: lost data, answered at once, no pass", r, USB_ERR_IO, "");

    /* the removal that looks once more: its failed flush is told only where it is answered */
    reset();
    sl[2].dev = 5;
    sl[2].sync[0] = USB_ERR_IO;
    r = rdcu_stor_remove(5);
    state("remove: a failed flush answered, told", r == USB_ERR_IO && told == 0x04);
    reset();
    sl[2].dev = 5;
    sl[2].sync[0] = USB_ERR_IO;
    pass_gen = 8;
    r = rdcu_stor_remove(5);
    state("remove: the device went meanwhile: not told, still owed", r == USB_ERR_NODEV && !told && lost[2]);

    reset();
    sl[2].dev = 5; sl[4].dev = 6;
    sl[2].sync[0] = USB_ERR_IO;
    r = rdcu_stor_remove(5);
    rdcu_stor_unsaid();
    state("a failure nobody got: kept for that device's disk alone", r == USB_ERR_IO && lost[2] && !lost[4]);
    lost[4] = 1;
    r = rdcu_stor_remove(6);
    rdcu_stor_unsaid();
    state("a kept loss told to nobody: owed again", r == USB_ERR_IO && lost[4]);
    r = rdcu_stor_remove(5);
    state("a failure nobody got: told by the next removal, although a flush would succeed", r == USB_ERR_IO && !sl[2].ejected);
    r = rdcu_stor_remove(5);
    state("a failure nobody got: and the one after made", r == USB_OK);

    /* record 0002, section 4.29 (question 262): the removal by UsbScsiRemove */
    reset();
    sl[2].dev = 5; sl[2].rmb = 1;
    r = rdcu_stor_eject(5);
    expect("a removable medium: allowed, then stopped and ejected", r, USB_OK, "S2 R2 S2 A2 L2 W ");
    state("a removable medium: ejected", sl[2].ejected == 1);

    reset();
    sl[1].dev = 4; sl[3].dev = 4; sl[3].rmb = 1;
    r = rdcu_stor_eject(4);
    expect("a fixed and a removable unit: each command only where it applies", r, USB_OK,
           "S1 S3 R1 S1 A1 R3 S3 A3 L3 W ");

    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    sl[3].allow = USB_ERR_IO;
    r = rdcu_stor_eject(4);
    expect("the second unit refuses the removal: the first stopped, the block layer told", r, USB_ERR_IO,
           "S1 S3 R1 S1 A1 R3 S3 A3 W ");
    state("the second unit refuses the removal: the first ejected, the second not", sl[1].ejected && !sl[3].ejected);

    reset();
    sl[0].dev = 6; sl[0].rmb = 1;
    sl[0].loej = USB_ERR_IO;
    r = rdcu_stor_eject(6);
    expect("the medium not ejected: flushed, not marked", r, USB_ERR_IO, "S0 R0 S0 A0 L0 W ");
    state("the medium not ejected: the slot not ejected", !sl[0].ejected);

    reset();
    sl[0].dev = 6; sl[0].rmb = 1;
    sl[0].allow = USB_ERR_NODEV;
    r = rdcu_stor_eject(6);
    expect("the device gone at the removal's first command", r, USB_ERR_NODEV, "S0 R0 S0 A0 W ");

    /* record 0012, section 11, reading 3: the test build's RdcUsbTestSyncFail, the n-th
       step of the passes failed with no command sent, or held s seconds and then made */
    reset();
    sl[2].dev = 5;
    rdcu_ej_syncfail = 1;
    r = rdcu_stor_eject(5);
    expect("syncfail 1: the first flush failed, no command, nothing stopped", r, USB_ERR_IO, "");
    state("syncfail 1: the unit as it was, the block layer not told", !sl[2].ejected && watched == 0);
    r = rdcu_stor_eject(5);
    expect("syncfail 1: one step only, the next removal made", r, USB_OK, "S2 R2 S2 A2 W ");

    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    rdcu_ej_syncfail = 2;
    r = rdcu_stor_eject(4);
    expect("syncfail 2: the second unit's flush failed in the first pass, nothing stopped", r, USB_ERR_IO, "S1 ");
    state("syncfail 2: both units as they were", !sl[1].ejected && !sl[3].ejected && watched == 0);

    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    rdcu_ej_syncfail = 4;
    r = rdcu_stor_eject(4);
    expect("syncfail 4: the second unit failed in the second pass, the first stopped", r, USB_ERR_IO,
           "S1 S3 R1 S1 A1 W ");
    state("syncfail 4: the first ejected, the second not", sl[1].ejected && !sl[3].ejected);
    r = rdcu_stor_eject(4);
    expect("syncfail 4: a second removal finishes the rest", r, USB_OK, "S1 S3 R1 S1 A1 W S1 S3 R1 R3 S3 A3 W ");
    state("syncfail 4: both ejected", sl[1].ejected && sl[3].ejected);

    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    rdcu_ej_syncfail = 3;
    r = rdcu_stor_eject(4);
    expect("syncfail 3: the first unit failed in the second pass, nothing stopped", r, USB_ERR_IO, "S1 S3 W ");
    state("syncfail 3: neither ejected", !sl[1].ejected && !sl[3].ejected);

    reset();
    sl[2].dev = 5;
    rdcu_ej_syncfail = 0x0F01;
    r = rdcu_stor_eject(5);
    expect("syncfail 0F01h: the first flush held 15 s, then made", r, USB_OK, "H15 S2 R2 S2 A2 W ");

    reset();
    sl[6].dev = 2;
    sl[6].sync[0] = USB_ERR_NODEV;
    rdcu_ej_syncfail = 0x0501;
    r = rdcu_stor_eject(2);
    expect("syncfail 0501h: the device gone during the hold", r, USB_ERR_NODEV, "H5 S6 ");

    reset();
    sl[2].dev = 5;
    rdcu_ej_syncfail = 0x0900;
    r = rdcu_stor_eject(5);
    expect("syncfail 0900h: no step named, nothing held", r, USB_OK, "S2 R2 S2 A2 W ");

    reset();
    sl[2].dev = 5;
    rdcu_ej_syncfail = 3;
    r = rdcu_stor_eject(7);
    expect("syncfail: a device with no slot counts no step", r, USB_ERR_PARAM, "");
    r = rdcu_stor_eject(5);
    expect("syncfail 3: the steps counted across removals", r, USB_OK, "S2 R2 S2 A2 W ");
    r = rdcu_stor_eject(5);
    expect("syncfail 3: the third step, the next removal's first flush", r, USB_ERR_IO, "S2 R2 S2 A2 W ");

    /* RDCU_FN_USBEJECT's: a failed flush answered after the core's pass (question 371) */
    reset();
    sl[2].dev = 5;
    r = rdcu_stor_remove(5);
    expect("remove: every unit stopped, no pass", r, USB_OK, "S2 R2 S2 A2 W ");

    reset();
    sl[2].dev = 5;
    sl[2].sync[0] = USB_ERR_IO;
    r = rdcu_stor_remove(5);
    expect("remove: a failed flush, the device still there", r, USB_ERR_IO, "S2 I W ");

    reset();
    sl[2].dev = 5;
    sl[2].sync[0] = USB_ERR_IO;
    pass_gen = 0;
    r = rdcu_stor_remove(5);
    expect("remove: a failed flush, the pass finds the device gone", r, USB_ERR_NODEV, "S2 I W ");

    reset();
    sl[2].dev = 5;
    sl[2].sync[0] = USB_ERR_IO;
    pass_gen = 9;
    r = rdcu_stor_remove(5);
    expect("remove: a failed flush, another device in its place", r, USB_ERR_NODEV, "S2 I W ");

    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    sl[3].sync[1] = USB_ERR_IO;
    pass_gen = 0;
    r = rdcu_stor_remove(4);
    expect("remove: the second pass's failure, the device gone", r, USB_ERR_NODEV, "S1 S3 R1 S1 A1 R3 S3 W I W ");

    /* the attention button's two steps (design record 0059) */
    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    r = rdcu_stor_may_stop(4);
    expect("may stop: flushed, nothing stopped", r, 0, "S1 S3 ");
    state("may stop: both units as they were", !sl[1].ejected && !sl[3].ejected && !listed);

    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    lost[3] = 1;
    r = rdcu_stor_may_stop(4);
    expect("may stop: data lost before", r, 1, "");
    r = rdcu_stor_may_stop(4);
    expect("may stop: told once", r, 0, "S1 S3 ");

    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    lost[3] = 1;
    pass_gen = 0;
    r = rdcu_stor_may_stop(4);
    expect("may stop: data lost, another device by the next pass: refused all the same", r, 1, "");

    reset();
    sl[2].dev = 5;
    bios[2] = 1;
    r = rdcu_stor_may_stop(5);
    expect("may stop: a BIOS disk", r, 2, "");

    reset();
    sl[2].dev = 5;
    sl[2].sync[0] = USB_ERR_IO;
    pass_gen = 0;
    r = rdcu_stor_may_stop(5);
    expect("may stop: the device gone", r, 0, "S2 I W ");

    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    list_full = 1;
    r = rdcu_stor_eject_unlisted(4);
    expect("unlisted: stopped with the list full", r, 0, "S1 S3 R1 S1 A1 R3 S3 A3 W ");
    state("unlisted: ejected, nothing listed", sl[1].ejected && sl[3].ejected && !listed);

    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    sl[3].sync[0] = USB_ERR_IO;
    r = rdcu_stor_eject_unlisted(4);
    expect("unlisted: a unit fails: not stopped", r, 1, "S1 S3 I W ");

    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    sl[3].sync[1] = USB_ERR_IO;
    r = rdcu_stor_eject_unlisted(4);
    expect("unlisted: a unit fails at its stop", r, 3, "S1 S3 R1 S1 A1 R3 S3 W I W ");

    reset();
    sl[1].dev = 4; sl[3].dev = 4;
    sl[1].sync[0] = USB_ERR_NODEV;
    r = rdcu_stor_may_stop(4);
    expect("may stop: one unit answers gone, the device there: refused", r, 1, "S1 I W ");

    reset();
    sl[2].dev = 5;
    sl[2].sync[0] = USB_ERR_NODEV;
    r = rdcu_stor_remove(5);
    expect("remove: gone already, no pass", r, USB_ERR_NODEV, "S2 ");

    reset();
    r = rdcu_stor_remove(5);
    expect("remove: not a storage device, no pass", r, USB_ERR_PARAM, "");

    reset();
    sl[2].dev = 5;
    bios[2] = 1;
    r = rdcu_stor_remove(5);
    expect("remove: a BIOS disk, refused, no pass", r, USB_ERR_BUSY, "");

    /* record 0002, section 4.28: the flush pass, two disks in blk_flush_all's order */
    reset();
    sl[0].dev = 1; sl[1].dev = 2;
    r = rdcu_slot_flush(0);
    r = r * 10 + rdcu_slot_flush(1);
    expect("flush: two disks, each flushed", r, 0, "S0 S1 ");
    state("flush: two flushes counted", fl.flushes == 2 && fl.failed == 0 && fl.passed == 0);

    reset();
    sl[0].dev = 1; sl[1].dev = 2;
    fence_in = 0;
    r = rdcu_slot_flush(0);
    expect("flush: a slow first disk, the bound passed during its command", r, -1, "S0 ");
    r = rdcu_slot_flush(1);
    expect("flush: the second disk after it passed over, no command", r, -1, "S0 ");
    state("flush: one failed, one passed over", fl.flushes == 1 && fl.failed == 1 && fl.passed == 1);

    reset();
    sl[0].dev = 1;
    fenced = 1;
    r = rdcu_slot_flush(0);
    expect("flush: the bound passed before the disk, no command", r, -1, "");

    reset();
    r = rdcu_slot_flush(2);
    expect("flush: no disk in the slot, no command", r, -2, "");

    reset();
    sl[3].dev = 1;
    sl[3].sync[0] = USB_ERR_NODEV;
    r = rdcu_slot_flush(3);
    expect("flush: the device gone during the command", r, -2, "S3 ");

    printf("ejmodel: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
