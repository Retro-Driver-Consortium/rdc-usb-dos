/* rdcuej.c - RDCUCORE.BIN: a USB storage device stopped for its removal, its
   cache flushed first (design record 0002, sections 4.25 and 4.29; design
   record 0012, section 6, step 4).

   Written new in rdc-usb-dos; not from WINUSB. WINUSB's msc_eject (its
   usb.c, WINF_USBEJECT) is not carried (D28): in its place, the storage
   core's UsbScsiRemovalSync and UsbScsiRemove (rdc-usb-function-drivers, rdcumsco.c,
   which is msc_eject's) on every logical unit of the device, in two passes. Compiled as part of
   rdcustor.c, which includes it; and alone by tests/dos-host/ejmodel.c, which
   gives it the storage core's slots and kprintf.

   rdcu_stor_eject(dev): dev is the device's index in the core's device table
   (USB_DEV's Index, which SCSI_SLOT_INFO's DevIndex names). Every slot of the
   storage core whose DevIndex is dev is a logical unit of it. First pass:
   UsbScsiRemovalSync (SYNCHRONIZE CACHE) on each; a failure ends the call with
   nothing stopped (what counts as flushed is the storage core's rule, its
   record 0004, section 13: any other answer is a failure, issue 0011's among
   them). A flush that succeeds says nothing of data lost before, so where a
   disk of the device may lack data (rdcu_slot_lost: a write that failed and
   was not made since, or a flush that failed before a suspend or before
   Windows; record 0002, section 4.55) the call ends with USB_ERR_IO before
   any command, at once, nothing stopped. It is told once: the next call goes
   on. Second pass, only where every unit synchronised: UsbScsiRemove
   on each (record 0002, section 4.29; the maintainers' answer to roadmap
   question 262), which synchronises once more, allows the medium's removal
   (PREVENT ALLOW MEDIUM REMOVAL) and, for a device that reports a removable
   medium, stops it and ejects it (START STOP UNIT, LoEj), then marks the slot
   ejected; a disk that refuses either command as not supported is still
   marked once flushed. The pass ends at the first failure, the units before
   it stopped. Then the block
   layer looks at the slots at once (rdcu_stor_watch), so that a stopped unit's
   drive letters read as empty when the call returns. Before either pass, a
   device of which any slot serves a BIOS disk (rdcu_slot_bios: DOS has drives
   of it through the BIOS, whose buffers no flush here reaches) is refused
   whole, nothing flushed or stopped.

   The answer: USB_OK, every unit stopped; USB_ERR_PARAM, the device has no
   slot (not a storage device, or no such device); USB_ERR_BUSY, a slot of it
   serves a BIOS disk, refused; USB_ERR_NODEV, a unit went
   during the call; USB_ERR_IO (or another USB_ERR_ the storage core gave), a
   flush failed or the device refused the removal. RDCU_FN_USBEJECT (rdcuapid.c) gives them as RDCU_E_OK,
   RDCU_E_BADFN, RDCU_E_DENIED (record 0012, section 6, exit code 4; roadmap
   question 222), RDCU_E_NODEV and RDCU_E_IO. Work context only: the storage
   core's commands wait, parked.

   rdcu_stor_remove(dev), RDCU_FN_USBEJECT's: rdcu_stor_eject, and where it
   ended in a failure that is not one of the answers above USB_ERR_IO, the core's
   worker pass made once (UsbWorkerIteration) and the block layer's look after
   it, before the answer. A device taken out while a command of the passes waits
   is gone for the core only at its next pass, so the command ends as a failed
   flush; after the pass, USB_ERR_NODEV where the device has left its place in
   the table or another has taken it (rdcu_dev_gen), the failure as it was
   otherwise (roadmap question 371). From the worker's own loop only, where
   nothing of the core or the block layer is on the stack: DOS's eject call of
   the test build keeps rdcu_stor_eject.

   The hot-plug slot's attention button (rdcuusbc.c; design record 0059) asks
   in two steps, so that a refusal leaves the disks as they were:
   rdcu_stor_may_stop(dev) is everything of rdcu_stor_eject before its second
   pass (the BIOS disk, the flush of every unit, the failure remembered),
   nothing stopped; rdcu_stor_eject_unlisted(dev) is rdcu_stor_eject with no
   row in the stopped list, so that a controller started again because its
   slot stays on serves its disks again. Both answer as the hot plug takes it,
   the RDCU_HPW_ numbers of rdcuplt.h: 0 where nothing stands against it (not a
   storage device, or one that left, among them), 1 data not written, 2 a disk
   in use, 3 not stopped.

   The test build only (record 0012, section 11, reading 3; roadmap question
   370), compiled with RDCU_TEST_BUILD alone (the builds check that the release
   image holds nothing of it): rdcu_ej_syncfail, the setting RdcUsbTestSyncFail,
   which rdcustor.c asks for in that build, 0 in both images the builds make
   (a reading's own build gives it, as RDCU_TEST_APMLATE is given). Its bits 0
   to 7 are n, its bits 8 to 15 s. Every step of the two passes counts one, in
   the order made, across the run: each first-pass flush and each
   second-pass UsbScsiRemove (whose own SYNCHRONIZE CACHE comes first). At the
   n-th step, with s 0, the step answers USB_ERR_IO with no command sent, as a
   SYNCHRONIZE CACHE the device failed leaves it (UsbScsiRemove ends at a
   failed flush before it changes anything); with s from 1, the step waits s
   seconds first, parked, and is then made as it would be. Each is logged
   before it acts. One step only, so that a second removal goes on as the
   device answers. */

void rdcu_stor_watch(void);
int rdcu_slot_bios(int slot);   /* 1: the slot's disk serves a BIOS disk */
int rdcu_slot_lost(int slot);   /* 1: the slot's disk may lack data; forgotten with that (section 4.55) */
int rdcu_slot_spent(int slot);  /* 1: refused for a kept loss before, nothing written since */
void blk_lost_heard(void);      /* rdculost.c: a removal begins; the last one's answer reached nobody */
void blk_lost_unheard(void);
u32 rdcu_dev_gen(u32 dev);      /* 0: no device at the index; else its generation, 1 up (rdcuapid.c) */
void UsbWorkerIteration(void);

/* the logical units the storage core holds as slots of device dev, and in
   *uas whether one of them is reached by UAS (the slot information's
   Protocol, 62h), for RDCU_FN_USBTREE's luns and driver (record 0007,
   section 12) */
/* The slots of one physical device. The DOS driver names a device by one index;
   the Windows driver numbers each of its storage interfaces apart and gives the
   test (rdcuvids.c): a removal is of every one of them */
int (*rdcu_stor_same)(u32 a, u32 b);

int rdcu_stor_same_dev(u32 a, u32 b)
{
    return a == b || (rdcu_stor_same != 0 && rdcu_stor_same(a, b));
}

u32 rdcu_stor_slots(u32 dev, u32 *uas)
{
    SCSI_SLOT_INFO si;
    u32 i, n = 0;
    *uas = 0;
    for (i = 0; i < UsbScsiSlotCount && i < SCSI_MAX_SLOTS; i++) {
        UsbScsiGetSlot((int)i, &si);
        if (si.DevIndex == 0xFF || !rdcu_stor_same_dev(si.DevIndex, dev)) continue;
        n++;
        if (si.Protocol == 0x62) *uas = 1;
    }
    return n;
}

#ifdef RDCU_TEST_BUILD
u32 rdcu_ej_syncfail;            /* the test build's RdcUsbTestSyncFail; 0 off */
static u32 ej_steps;            /* the steps of the passes made so far, for it */

/* USB_OK where the step goes on; the injected failure where not */
static int ej_test(u32 dev, u32 slot)
{
    u32 n = rdcu_ej_syncfail & 0xFF, s = (rdcu_ej_syncfail >> 8) & 0xFF;
    ej_steps++;
    if (n == 0 || ej_steps != n) return USB_OK;
    if (s == 0) {
        kprintf("test: device %lu: step %lu (slot %lu) failed as RdcUsbTestSyncFail asks, no command sent\n", dev,
                ej_steps, slot);
        return USB_ERR_IO;
    }
    kprintf("test: device %lu: step %lu (slot %lu) held %lu s as RdcUsbTestSyncFail asks\n", dev, ej_steps, slot, s);
    OsSleepMs(s * 1000UL);
    kprintf("test: device %lu: step %lu (slot %lu) made after the hold\n", dev, ej_steps, slot);
    return USB_OK;
}
#endif

static int ej_owed;             /* a flush or stop of this removal failed, and its caller is not answered yet */
void rdcu_slot_failed(int slot);        /* rdcubm.c, section 4.55: the slot's disk may lack data, kept by its name */
void rdcu_slot_told(void);              /* and told by the answer now given */

static void ej_failed(int slot, int st)
{
    if (st == USB_ERR_NODEV) return;    /* it went: the slots' watch marks it */
    rdcu_slot_failed(slot);
    ej_owed = 1;
}

/* the caller is answered that data was not written */
static int ej_say(int answer)
{
    if (ej_owed) rdcu_slot_told();
    ej_owed = 0;
    return answer;
}

static int ej_told;             /* the last removal's answer was a kept loss: no command was sent */

/* 1: a disk of the mask's slots may lack data. Each is asked, so that all are told at once */
static int ej_lost(u32 mask)
{
    int i, lost = 0;
    for (i = 0; i < SCSI_MAX_SLOTS; i++)
        if (mask & (1UL << i)) lost |= rdcu_slot_lost(i);
    return lost;
}

/* The first pass: the device's slots in *slots and their number in *count;
   refused for a BIOS disk, a flush that fails now or one that failed before.
   Nothing is stopped. */
static int ej_before(u32 dev, u32 *slots, u32 *count)
{
    SCSI_SLOT_INFO si;
    u32 i, mask = 0, n = 0;
    int st;
    ej_told = 0;
    ej_owed = 0;
    blk_lost_heard();
    for (i = 0; i < UsbScsiSlotCount && i < SCSI_MAX_SLOTS; i++) {
        UsbScsiGetSlot((int)i, &si);
        if (si.DevIndex == 0xFF || !rdcu_stor_same_dev(si.DevIndex, dev)) continue;
        mask |= 1UL << i;
        n++;
    }
    if (n == 0) {
        kprintf("device %lu: no storage slot: not stopped\n", dev);
        return USB_ERR_PARAM;
    }
    for (i = 0; i < SCSI_MAX_SLOTS; i++) {
        if ((mask & (1UL << i)) && rdcu_slot_bios((int)i)) {
            kprintf("device %lu: slot %lu serves a BIOS disk: refused, nothing stopped\n", dev, i);
            return USB_ERR_BUSY;
        }
    }
    /* section 4.55, asked before the flushes: the answer is then given at once, and a
       caller whose wait has a bound hears it */
    if (ej_lost(mask)) {
        ej_told = 1;
        kprintf("device %lu: a write or a flush failed before: nothing stopped; asked again, it goes on\n", dev);
        return USB_ERR_IO;
    }
    for (i = 0; i < SCSI_MAX_SLOTS; i++) {
        if (!(mask & (1UL << i))) continue;
#ifdef RDCU_TEST_BUILD
        if ((st = ej_test(dev, i)) == USB_OK)
#endif
        {
            /* refused once, then let go (the class's issue 0017). Where a kept loss was
               that refusal, the core does not know of it: it is asked again at once */
            int spent = rdcu_slot_spent((int)i);
            st = UsbScsiRemovalSync((int)i);
            if (st == USB_ERR_IO && spent) st = UsbScsiRemovalSync((int)i);
        }
        if (st != USB_OK) {
            kprintf("device %lu: slot %lu did not flush its cache (%d): nothing stopped\n", dev, i, st);
            ej_failed((int)i, st);
            return st;
        }
        kprintf("device %lu: slot %lu flushed its cache\n", dev, i);
    }
    *slots = mask;
    *count = n;
    return USB_OK;
}

static int ej_stopping;          /* ej_stop got past the first pass */

static int ej_stop(u32 dev, int listed)
{
    u32 i, mask = 0, n = 0;
    int st = ej_before(dev, &mask, &n);
    if (st != USB_OK) return st;
    ej_stopping = 1;
    (void)listed;
#ifdef RDCU_STOP_KEEP
    if (listed && !rdcu_stopped_room(mask)) {     /* no stop that a hand-over would forget */
        kprintf("device %lu: eight stopped devices are listed: not stopped\n", dev);
        return RDCU_STOR_FULL;
    }
#endif
    for (i = 0; i < SCSI_MAX_SLOTS; i++) {
        if (!(mask & (1UL << i))) continue;
#ifdef RDCU_TEST_BUILD
        if ((st = ej_test(dev, i)) == USB_OK)
#endif
        st = UsbScsiRemove((int)i);
        if (st != USB_OK) {
            kprintf("device %lu: slot %lu was not stopped (%d); the slots before it were\n", dev, i, st);
            ej_failed((int)i, st);
            rdcu_stor_watch();
            return st;
        }
#ifdef RDCU_STOP_KEEP
        if (listed) (void)rdcu_stopped_add((int)i);     /* kept across a hand-over (record 0010, section 24.4) */
#endif
        kprintf("device %lu: slot %lu stopped\n", dev, i);
    }
    rdcu_stor_watch();
    kprintf("device %lu: %lu slot(s) stopped: it can be removed\n", dev, n);
    return USB_OK;
}

/* section 4.55: the last removal's failure reached nobody: told by the next of the same disks */
void rdcu_stor_unsaid(void) { blk_lost_unheard(); }

int rdcu_stor_eject(u32 dev) { return ej_say(ej_stop(dev, 1)); }

/* rdcu_stor_eject's answer as the hot plug takes it: 0, 2 for a BIOS disk,
   else `other`. A unit gone is the device gone only where the core's pass says
   so: its other units may not have been flushed. */
static int ej_why(u32 dev, u32 gen, int st, int other)
{
    if (st == USB_OK || st == USB_ERR_PARAM) return 0;
    if (st == USB_ERR_BUSY) return 2;
    /* data is known lost, told by this answer: whatever the device does next */
    if (ej_told) return other;
    UsbWorkerIteration();
    rdcu_stor_watch();
    if (rdcu_dev_gen(dev) == gen) return ej_say(other);
    kprintf("device %lu: it went during its removal\n", dev);
    return 0;
}

/* a failure before the stops is data not written, one at a stop "not stopped" */
int rdcu_stor_eject_unlisted(u32 dev)
{
    u32 gen = rdcu_dev_gen(dev);
    int st;
    ej_stopping = 0;
    st = ej_stop(dev, 0);
    return ej_why(dev, gen, st, ej_stopping ? 3 : 1);
}

int rdcu_stor_may_stop(u32 dev)
{
    u32 mask, n, gen = rdcu_dev_gen(dev);
    int st = ej_before(dev, &mask, &n);
    return ej_why(dev, gen, st, 1);
}

int rdcu_stor_remove(u32 dev)
{
    u32 gen = rdcu_dev_gen(dev);
    int st = ej_stop(dev, 1);
    /* a kept loss is answered at once: a pass could outlast a caller's bound, and again
       at each try */
    if (st == USB_OK || st == USB_ERR_PARAM || st == USB_ERR_BUSY || st == USB_ERR_NODEV || ej_told) return st;
#ifdef RDCU_STOP_KEEP
    if (st == RDCU_STOR_FULL) return st;
#endif
    UsbWorkerIteration();
    rdcu_stor_watch();
    if (rdcu_dev_gen(dev) == gen) return ej_say(st);
    kprintf("device %lu: it went during its removal\n", dev);
    return USB_ERR_NODEV;
}
