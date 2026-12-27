/* rdcustop.c - a USB storage device stopped for its removal stays stopped while
   the controllers pass between the DOS driver and the Windows driver (design
   record 0010, section 24.4). Compiled as part of src/dos/rdcustor.c, and alone
   by tests/dos-host/stoplistmodel.c.

   Written new in rdc-usb-dos; not from WINUSB.

   The rows are the hand-over tables' (rdcuho.h, RDHO_STOP), in the DOS driver's
   memory, and are the one list of both sides: the DOS driver writes them in
   place, the VxD through its mapping of the tables. The host gives a slot's
   place (rdcu_slot_place: 0 where it is not known). */

int rdcu_slot_place(int slot, u32 *port, u32 *route);
int rdcu_stor_same_dev(u32 a, u32 b);      /* rdcuej.c */

static RDHO_STOP *stop_rows;            /* RDHO_STOP_MAX rows; NULL: none kept */
static u32 stop_met;                    /* a bit for each row a slot was at, this pass of the watch */

void rdcu_stop_rows_use(RDHO_STOP *rows)
{
    stop_rows = rows;
}

#ifndef RDCU_POLL_CLASSES       /* PCI Express hot plug is the DOS image's alone */
static volatile u32 stop_gone;  /* a bit for each row whose controller was reported gone, not yet dropped */
static volatile u32 stop_busy;  /* the watch is between its first row looked at and the end of its pass */

static void stopped_due(void)
{
    u32 i, due = stop_gone;
    stop_gone &= ~due;
    for (i = 0; stop_rows != NULL && i < RDHO_STOP_MAX; i++)
        if (due & (1UL << i)) {
            stop_rows[i].route = stop_rows[i].port = 0;
            stop_rows[i].applied = 0;
            stop_rows[i].seen = 0;
            stop_rows[i].here = 0;
        }
}

/* A controller the hot plug reported gone, after its button's stop too: its
   function left and what was on it with it, so what comes to its places next
   is new. The report can be read while the watch is parked inside a row: its
   rows are then dropped at the end of that pass, else at once, so that a
   hand-over which no pass follows does not carry them. A place's word above
   its low byte is the controller (rdcuplac.h). */
void rdcu_stopped_gone(u32 bdf)
{
    u32 i;
    for (i = 0; stop_rows != NULL && i < RDHO_STOP_MAX; i++)
        if (stop_rows[i].port != 0 && stop_rows[i].port >> 8 == bdf) stop_gone |= 1UL << i;
    if (!stop_busy) stopped_due();
}
#else
#define stopped_due() ((void)0)
#endif

static RDHO_STOP *stop_row(u32 port, u32 route)
{
    u32 i;
    if (stop_rows == NULL || port == 0) return NULL;
    for (i = 0; i < RDHO_STOP_MAX; i++)
        if (stop_rows[i].port == port && stop_rows[i].route == route) return &stop_rows[i];
    return NULL;
}

/* 1: the slots of the mask, all of one device, can be kept in the list: where it
   is full, a new stop is refused rather than one forgotten */
int rdcu_stopped_room(u32 mask)
{
    u32 port, route, i;
    if (stop_rows == NULL) return 1;
    for (i = 0; i < SCSI_MAX_SLOTS; i++) {
        u32 r;
        if (!(mask & (1UL << i)) || !rdcu_slot_place((int)i, &port, &route) || port == 0 ||
            stop_row(port, route) != NULL)
            continue;
        for (r = 0; r < RDHO_STOP_MAX; r++)
            if (stop_rows[r].port == 0) return 1;
        return 0;
    }
    return 1;
}

/* a slot's device was stopped on this side. 1: kept */
int rdcu_stopped_add(int slot)
{
    u32 port, route, i;
    RDHO_STOP *row;
    if (stop_rows == NULL || !rdcu_slot_place(slot, &port, &route) || port == 0) return 0;
    row = stop_row(port, route);
    for (i = 0; row == NULL && i < RDHO_STOP_MAX; i++)
        if (stop_rows[i].port == 0) {
            row = &stop_rows[i];
            row->applied = 0;
        }
    if (row == NULL) return 0;
    row->port = port;
    row->route = route;
#ifndef RDCU_POLL_CLASSES
    stop_gone &= ~(1UL << (row - stop_rows));   /* a new stop, not the gone controller's */
#endif
    row->applied |= (u16)(1U << slot);
    row->seen = 1;
    row->here = 1;
    return 1;
}

/* 1: the slot's device is one stopped for its removal */
int rdcu_stopped_at(int slot)
{
    u32 port, route;
    return stop_rows != NULL && rdcu_slot_place(slot, &port, &route) && stop_row(port, route) != NULL;
}

/* 1: every slot of the device at this index of the class's list was stopped here:
   one unit still running and the device is not said to be stopped */
int rdcu_stopped_dev(u32 dev)
{
    SCSI_SLOT_INFO si;
    u32 i, port, route;
    RDHO_STOP *row;
    int any = 0;
    for (i = 0; stop_rows != NULL && i < UsbScsiSlotCount && i < SCSI_MAX_SLOTS; i++) {
        UsbScsiGetSlot((int)i, &si);
        if (si.DevIndex == 0xFF || !rdcu_stor_same_dev(si.DevIndex, dev)) continue;
        if (!rdcu_slot_place((int)i, &port, &route)) return 0;
        row = stop_row(port, route);
        if (row == NULL || !(row->applied & (1U << i))) return 0;
        any = 1;
    }
    return any;
}

/* At a hand-over, by the VxD alone, which is there at both ends: every row is to
   be applied again by the side that takes the controllers. */
void rdcu_stopped_hand_over(void)
{
    u32 i;
    if (stop_rows == NULL) return;
    for (i = 0; i < RDHO_STOP_MAX; i++) {
        stop_rows[i].applied = 0;
        stop_rows[i].seen = 0;
        stop_rows[i].here = 0;
    }
}

/* A controller of this side is being stopped with its devices on it: what leaves
   with it was not pulled. No row is taken as seen; one whose device is still met
   at the next pass is as before. */
void rdcu_stopped_unseen(void)
{
    u32 i;
    for (i = 0; stop_rows != NULL && i < RDHO_STOP_MAX; i++) stop_rows[i].seen = 0;    /* a controllers' stop */
}

/* The watch, for a slot with a device, before a disk of it is given a letter.
   1: the disk is not to be given one now: its device was stopped on the other
   side, and is stopped here first. A stop that fails leaves it so, asked again
   at the next pass. */
static int stopped_hold(int slot, int medium)
{
    u32 port, route;
    RDHO_STOP *row;
    if (stop_rows == NULL || !rdcu_slot_place(slot, &port, &route)) return 0;
#ifndef RDCU_POLL_CLASSES
    stop_busy = 1;
#endif
    row = stop_row(port, route);
    if (row == NULL) return 0;
    stop_met |= 1UL << (row - stop_rows);
    row->seen = 1;
    /* made on this side: a unit left running (its stop failed) is the user's to stop */
    if (row->here || (row->applied & (1U << slot))) return 0;
    if (!medium) return 0;
    if (UsbScsiRemove(slot) != USB_OK) return 1;
    row->applied |= (u16)(1U << slot);
    kprintf("slot %d: stopped before for removal: stopped again\n", slot);
    return 1;
}

/* After the watch's pass over every slot: a row whose device was there and has
   left is dropped, so that what is plugged in next is a new one. */
static void stopped_left(void)
{
    u32 i;
    for (i = 0; stop_rows != NULL && i < RDHO_STOP_MAX; i++)
        if (stop_rows[i].port != 0 && stop_rows[i].seen && !(stop_met & (1UL << i))) {
            stop_rows[i].port = stop_rows[i].route = 0;
            stop_rows[i].applied = 0;
            stop_rows[i].seen = 0;
            stop_rows[i].here = 0;
        } else if (stop_rows[i].port != 0 && !(stop_met & (1UL << i))) {
            /* not here: whenever it comes it is stopped again */
            stop_rows[i].applied = 0;
            stop_rows[i].here = 0;
        }
    stop_met = 0;
#ifndef RDCU_POLL_CLASSES
    stop_busy = 0;
#endif
    stopped_due();
}
