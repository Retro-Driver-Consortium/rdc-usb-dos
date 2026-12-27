/* stoplistmodel.c - host test of the list of devices stopped for their removal
   (src/common/rdcustop.c, design record 0010, section 24.4), with the storage
   class and the slots' places faked. The two sides of a hand-over are one list
   in turn: rdcu_stopped_hand_over is what comes between them.

   Written new in rdc-usb-dos; test code. */
#include <stdio.h>
#include <string.h>
#include "rdcuho.h"

typedef unsigned long u32;
typedef unsigned short u16;

#define SCSI_MAX_SLOTS  16
#define USB_OK          0

typedef struct { unsigned DevIndex; } SCSI_SLOT_INFO;

static u32 UsbScsiSlotCount = SCSI_MAX_SLOTS;
static struct { unsigned dev; u32 port, route; int removes; int fails; } slots[SCSI_MAX_SLOTS];

static void UsbScsiGetSlot(int i, SCSI_SLOT_INFO *si)
{
    si->DevIndex = slots[i].dev;
}

static int UsbScsiRemove(int i)
{
    if (slots[i].fails) return 1;
    slots[i].removes++;
    return USB_OK;
}

static void kprintf(const char *f, ...)
{
    (void)f;
}

/* rdcuej.c's: one index a device here (the other case is vapimodel.c's) */
int rdcu_stor_same_dev(u32 a, u32 b)
{
    return a == b;
}

#include "rdcustop.c"

int rdcu_slot_place(int slot, u32 *port, u32 *route)
{
    if (slots[slot].port == 0) return 0;
    *port = slots[slot].port;
    *route = slots[slot].route;
    return 1;
}

static RDHO_STOP rows[RDHO_STOP_MAX];
static int failures;

static void check(int ok, const char *what)
{
    if (ok) return;
    printf("FAIL %s\n", what);
    failures++;
}

static void fresh(void)
{
    int i;
    memset(rows, 0, sizeof(rows));
    memset(slots, 0, sizeof(slots));
    for (i = 0; i < SCSI_MAX_SLOTS; i++) slots[i].dev = 0xFF;
    stop_met = 0;
    rdcu_stop_rows_use(rows);
}

static void plug(int slot, unsigned dev, u32 port, u32 route)
{
    slots[slot].dev = dev;
    slots[slot].port = port;
    slots[slot].route = route;
    slots[slot].removes = 0;
    slots[slot].fails = 0;
}

static void pull(int slot)
{
    slots[slot].dev = 0xFF;
    slots[slot].port = slots[slot].route = 0;
}

/* one pass of the watch: every slot with a device, then the rows whose device
   has left. A bit for each slot held back from a letter. */
static u32 pass(void)
{
    u32 held = 0;
    int i;
    for (i = 0; i < SCSI_MAX_SLOTS; i++)
        if (slots[i].dev != 0xFF && stopped_hold(i, 1)) held |= 1UL << i;
    stopped_left();
    return held;
}

static int used(void)
{
    int i, n = 0;
    for (i = 0; i < RDHO_STOP_MAX; i++)
        if (rows[i].port != 0) n++;
    return n;
}

int main(void)
{
    int i;

    fresh();
    rdcu_stop_rows_use(NULL);
    plug(0, 0, 3, 0);
    check(!rdcu_stopped_add(0) && !rdcu_stopped_at(0) && !rdcu_stopped_dev(0) && pass() == 0, "with no rows nothing is kept");

    fresh();
    plug(0, 0, 3, 0x21);
    check(!rdcu_stopped_at(0), "a disk not stopped is not one stopped");
    check(rdcu_stopped_add(0) == 1 && used() == 1, "a stop is kept");
    check(rdcu_stopped_at(0) && rdcu_stopped_dev(0), "the slot and the device say they are stopped");
    check(!rdcu_stopped_dev(1), "another device is not stopped");
    check(pass() == 0 && slots[0].removes == 0, "the side that stopped it does not stop it again");
    check(used() == 1, "the row stays while the device is there");

    /* a hand-over: the other side stops it before it gets a letter */
    rdcu_stopped_hand_over();
    check(!rdcu_stopped_dev(0), "after a hand-over the stop is not yet applied here");
    check(pass() == 1 && slots[0].removes == 1, "the other side stops it again and holds it back");
    check(pass() == 0 && slots[0].removes == 1, "once, not at every pass");
    check(rdcu_stopped_dev(0), "it is stopped on the other side too");

    /* the same port behind another hub is another device */
    plug(1, 1, 3, 0x22);
    check(!rdcu_stopped_at(1), "another route on the same port is another place");
    check(pass() == 0 && slots[1].removes == 0, "and its disk is not touched");

    /* taken out and plugged in again: a new one */
    pull(0);
    pull(1);
    pass();
    check(used() == 0, "a row whose device was seen to leave is dropped");
    plug(0, 0, 3, 0x21);
    check(pass() == 0 && slots[0].removes == 0 && !rdcu_stopped_at(0), "plugged in again it works");

    /* Each hand-over in turn, the device left in: stopped in DOS, Windows started (the DOS
       driver's controllers stop, then the VxD takes them), Windows ended, Windows started a
       second time, a suspend. Each side sees the slot empty between. */
    fresh();
    plug(0, 0, 5, 0);
    rdcu_stopped_add(0);
    pass();
    {
        static const char *over[] = { "stopped after DOS to Windows", "stopped after Windows to DOS",
                                      "stopped after a second start of Windows",
                                      "stopped after that Windows ended", "stopped after a controllers' restart" };
        int n;
        for (n = 0; n < 5; n++) {
            /* the side that gives them up: the DOS driver by its controllers' stop, the
               VxD as it closes */
            if (n == 1 || n == 3) rdcu_stopped_hand_over();
            else rdcu_stopped_unseen();
            pull(0);
            pass();
            if (n == 0 || n == 2) rdcu_stopped_hand_over();     /* the VxD, as it takes them */
            pass();
            plug(0, 0, 5, 0);
            check(pass() == 1 && rdcu_stopped_dev(0), over[n]);
        }
    }
    pull(0);
    pass();
    plug(0, 0, 5, 0);
    check(pass() == 0 && !rdcu_stopped_at(0), "and a replug ends it");

    /* one controller's stop while a unit whose own stop failed stands on another */
    fresh();
    plug(0, 0, 5, 0);
    plug(1, 0, 5, 0);
    rdcu_stopped_add(0);
    pass();
    rdcu_stopped_unseen();
    check(pass() == 0 && slots[1].removes == 0, "another controller's stop leaves a running unit running");

    /* stopped, then a hand-over, and not yet enumerated by the side that takes */
    fresh();
    plug(0, 0, 5, 0);
    rdcu_stopped_add(0);
    rdcu_stopped_hand_over();
    pull(0);
    pass();
    pass();
    check(used() == 1, "a row not yet seen on this side is not dropped");
    plug(0, 0, 5, 0);
    check(pass() == 1 && slots[0].removes == 1, "and applies when its device comes");

    /* a controller reported gone: its places alone are dropped, seen or not */
    fresh();
    plug(0, 0, 0x100 << 8 | 2, 0);
    plug(1, 1, 0x101 << 8 | 2, 0);
    rdcu_stopped_add(0);
    rdcu_stopped_add(1);
    rdcu_stopped_unseen();
    rdcu_stopped_gone(0x100);
    check(used() == 1 && !rdcu_stopped_at(0) && rdcu_stopped_at(1), "a gone controller's places alone are dropped");
    rdcu_stopped_hand_over();
    check(pass() == 2, "what comes to a dropped place is new");

    /* reported while the watch is inside a pass, then stopped again before its end */
    fresh();
    plug(0, 0, 0x100 << 8 | 2, 0);
    plug(1, 1, 0x101 << 8 | 2, 0);
    rdcu_stopped_add(0);
    rdcu_stopped_add(1);
    stopped_hold(1, 1);
    rdcu_stopped_gone(0x100);
    check(used() == 2 && rdcu_stopped_at(0), "a report inside a pass changes no row");
    stopped_hold(0, 1);
    stopped_left();
    check(used() == 1 && !rdcu_stopped_at(0) && rdcu_stopped_at(1), "and drops them at its end");
    rdcu_stopped_add(0);
    stopped_hold(1, 1);
    stopped_hold(0, 1);
    rdcu_stopped_gone(0x100);
    rdcu_stopped_add(0);
    stopped_left();
    check(used() == 2 && rdcu_stopped_at(0), "a new stop at the place is not the gone controller's");

    /* a stop that fails leaves the disk without a letter, asked again */
    fresh();
    plug(2, 0, 7, 0);
    rdcu_stopped_add(2);
    rdcu_stopped_hand_over();
    slots[2].fails = 1;
    check(pass() == 4 && pass() == 4 && used() == 1, "a failed stop holds the disk back at every pass");
    slots[2].fails = 0;
    check(pass() == 4 && slots[2].removes == 1, "and is made when it can be");

    /* a slot with no medium yet is not stopped, and not held */
    fresh();
    plug(0, 0, 9, 0);
    rdcu_stopped_add(0);
    rdcu_stopped_hand_over();
    check(stopped_hold(0, 0) == 0 && slots[0].removes == 0, "no medium: nothing to stop yet");
    stopped_left();
    check(stopped_hold(0, 1) == 1 && slots[0].removes == 1, "stopped once the medium is there");

    /* several units of one device */
    fresh();
    plug(0, 0, 4, 0);
    plug(1, 0, 4, 0);
    rdcu_stopped_add(0);
    rdcu_stopped_add(1);
    check(used() == 1, "one row a place");
    rdcu_stopped_hand_over();
    check(pass() == 3 && slots[0].removes == 1 && slots[1].removes == 1, "each unit is stopped on the other side");

    /* the device came back under another slot before the watch ran */
    fresh();
    plug(0, 0, 6, 0);
    rdcu_stopped_add(0);
    pull(0);
    plug(3, 1, 6, 0);
    check(!rdcu_stopped_dev(1), "a slot the stop was not applied to does not say it is stopped");

    /* a place not known, and a full list */
    fresh();
    plug(0, 0, 0, 0);
    check(!rdcu_stopped_add(0) && used() == 0, "a place not known is not kept");
    fresh();
    for (i = 0; i < RDHO_STOP_MAX; i++) {
        plug(i, (unsigned)i, (u32)i + 1, 0);
        check(rdcu_stopped_add(i) == 1, "eight stops are kept");
    }
    plug(RDHO_STOP_MAX, RDHO_STOP_MAX, 100, 0);
    check(!rdcu_stopped_add(RDHO_STOP_MAX), "a ninth is said not to be kept");
    check(rdcu_stopped_add(0) == 1 && used() == RDHO_STOP_MAX, "one already kept is still kept");

    /* one unit of a device stopped and another not: it is not said to be stopped */
    fresh();
    plug(0, 0, 8, 0);
    plug(1, 0, 8, 0);
    rdcu_stopped_add(0);
    check(!rdcu_stopped_dev(0), "a device with a unit still running is not stopped");
    rdcu_stopped_add(1);
    check(rdcu_stopped_dev(0), "with every unit stopped it is");

    /* a removal that stopped one unit and failed on the next: the watch of this
       side stops nothing by itself */
    fresh();
    plug(0, 0, 8, 0);
    plug(1, 0, 8, 0);
    rdcu_stopped_add(0);
    check(pass() == 0 && slots[1].removes == 0, "a unit whose stop failed is left to the user");
    rdcu_stopped_hand_over();
    check(pass() == 3 && slots[0].removes == 1 && slots[1].removes == 1, "after a hand-over the whole device is stopped");

    /* a full list has no room for another place, so that the caller refuses the
       removal; no row is given up for it */
    fresh();
    plug(0, 0, 1, 0);
    check(rdcu_stopped_room(1), "an empty list has room");
    for (i = 0; i < RDHO_STOP_MAX; i++) {
        plug(i, (unsigned)i, (u32)i + 1, 0);
        rdcu_stopped_add(i);
    }
    rdcu_stopped_hand_over();
    plug(RDHO_STOP_MAX, RDHO_STOP_MAX, 50, 0);
    check(!rdcu_stopped_room(1UL << RDHO_STOP_MAX), "a full list has no room for a new place");
    check(rdcu_stopped_room(1UL << 3), "a place already listed needs none");
    check(!rdcu_stopped_add(RDHO_STOP_MAX) && used() == RDHO_STOP_MAX && rdcu_stopped_at(0), "and no row is given up");
    pull(0);
    plug(0, 0, 0, 0);
    check(rdcu_stopped_room(1), "a place not known takes no row");
    rdcu_stop_rows_use(NULL);
    check(rdcu_stopped_room(1UL << RDHO_STOP_MAX), "with no list nothing is refused");

    if (!failures) printf("stoplistmodel: passed\n");
    return failures ? 1 : 0;
}
