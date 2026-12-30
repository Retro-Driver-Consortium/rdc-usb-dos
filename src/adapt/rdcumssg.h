/* Storage glue for this host, from rdc-usb-function-drivers (record 0040).
 * Copyright (c) 2026 Retro Driver Consortium.
 */
#ifndef RDCUMSSG_H
#define RDCUMSSG_H

#include "rdcuclcb.h"
#include "rdcumssc.h"

int MscExecuteWrite(SCSI_REQ *req, int *uncertain);
/* 1: the slot's unit has writes its device has not confirmed. Nothing is sent */
int RdcuMsSlotUnflushed(int slot);

/* The host's part in choosing UAS (record 0046, sections 9.2 and 9.4).
   rdcu_uas_hold_bot: nonzero where this device is to stay on Bulk-Only for
   a reason of the host's; HasBot, that it has a Bulk-Only alternate too.
   rdcu_uas_bios_may_be: whether a disk of that many
   512-byte sectors (hi:lo) may be one the BIOS numbers; asked at SuperSpeed
   before anything of UAS is sent. Work. */
int rdcu_uas_hold_bot(RDCU_DEV *Dev, int HasBot);
int rdcu_uas_bios_may_be(ULONG lo, ULONG hi);
/* The list of drives kept off UAS for the run, emptied (a new run). */
void MscUasForget(void);

/* The storage glue's contract form (rdcumssg.c), in place of the seam's
   entries that rdcumssc.h declared until the seam's end. MscAttach: one
   storage instance a device (RDCUCL_E_BUSY for a second), the unit core's
   attach through the twin with the slot layer's calls around it, as the
   seam's; MscDetach: every storage instance of the device detached, the
   slots let go told (work, outside every entry; may wait); MscLeft: after
   the twin's absence of a device, the slots it let go told; MscService:
   the twin's service of the class, the slots let go by a detach owed
   told, then the slot layer's service; MscTick: the twin's tick of the
   class. MscRow names them for the class binding (rdcuclcb.h), every
   mass storage interface (class 08h, every subclass) */
RDCUCL_STATUS MscAttach(RDCU_HOST *Host, RDCU_DEV *Dev, const UCHAR *If, const UCHAR *End);
void    MscDetach(RDCU_DEV *Dev);
void    MscLeft(RDCU_DEV *Dev);
void    MscService(void);
void    MscTick(void);
extern const RDCUCL_CB_ROW MscRow;                  /* rdcumssg.c */
/* A port reset of the device a host asks, through its storage instance
   (RdcuClChReset): RDCUCL_OK; RDCUCL_E_PARAM with no storage instance on
   it; else the reset's status. Work, outside every entry. May wait */
RDCUCL_STATUS MscResetDevice(RDCU_DEV *Dev);
/* Whether a storage instance is bound on the device (the seam's
   USB_FUNC_STORAGE). Any context, while the device is presented */
BOOLEAN MscBound(RDCU_DEV *Dev);

#endif /* RDCUMSSG_H */
