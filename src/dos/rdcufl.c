/* rdcufl.c - RDCUCORE.BIN: one disk's cache flushed before the controllers
   stop (design record 0002, section 4.28).

   Written new in rdc-usb-dos; not from WINUSB. Compiled as part of rdcustor.c,
   which includes it and gives blk.c's flush of each disk to rdcu_slot_flush;
   and alone by tests/dos-host/ejmodel.c, which gives it the storage core's
   slots, rdcu_stop_fenced and kprintf.

   rdcu_slot_flush(slot): SYNCHRONIZE CACHE by the storage core's UsbScsiSync,
   which answers USB_OK also for a device that does not know the command or has
   no medium. A slot whose device is gone is counted and not asked. Asked first, for each disk, whether the stop's bound has passed
   (rdcu_stop_fenced, rdcuusb.c): blk_flush_all goes over every disk, and a
   flush that outlasted the bound must not be followed by another, so a disk
   asked after the bound has passed is passed over with no command (question
   270). 0 flushed; -2 the disk gone; -1 an error or passed over. Work context:
   the command parks. */

u32 rdcu_stop_fenced(void);     /* rdcuusb.c: 1 once the stop's bound has passed */

static struct {
    u32 flushes, failed, passed, absent;
} fl;

static int rdcu_slot_flush(int slot)
{
    int r;
    if (rdcu_stop_fenced()) {
        fl.passed++;
        kprintf("slot %d: not flushed: the stop's bound has passed\n", slot);
        return -1;
    }
    if (!UsbScsiSlotPresent(slot)) {
        fl.absent++;
        return -2;
    }
    r = UsbScsiSync(slot);
    fl.flushes++;
    if (r == USB_OK) {
        kprintf("slot %d: the device flushed its cache\n", slot);
        return 0;
    }
    /* one that went during the command is gone, not one that failed */
    if (r == USB_ERR_NODEV) fl.absent++;
    else fl.failed++;
    kprintf("slot %d: the device did not flush its cache (%d)\n", slot, r);
    return r == USB_ERR_NODEV ? -2 : -1;
}
