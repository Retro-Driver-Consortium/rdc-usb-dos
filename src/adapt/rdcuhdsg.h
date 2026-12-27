/*
 * rdcuhdsg.h - the HID core's glue for a host of rdc-usb-core's host
 * contract (rdcuhost.h): the row of the class binding
 * (src/adapt/rdcuclcb.h), the two calls by which such a host is given the
 * events, and the calls without an instance that act on every one (design
 * record 0016, section 6, step 7b; record 0008, section 19). rdcuhdsg.c
 * runs the core's class table (rdcuhdin.h, RdcuHidClass) through the seam
 * host's twin (src/adapt/rdcuclch.h) and the adapter's contract form; the
 * class table's entries take the core's device (RDCU_DEV).
 *
 * A host includes this file itself: rdcuhdin.h no longer includes it
 * (design record 0040; rdc-usb-function-drivers' record 0051). The core's
 * files do not include this file.
 *
 * The glue's form for a host of rdc-usb-core's interim seam, the other
 * side of the build switch RDCU_ON_CONTRACT (record 0008, sections 18 and
 * 19), was removed with the seam (rdc-usb-core's record 0056, step 11):
 * this form is the only one, whether or not the switch is defined.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUHDSG_H
#define RDCUHDSG_H

#include "rdcuclcb.h"
#include "rdcuhdin.h"

/* The host's: the events, as the core gave them, deferred (the interrupt transfer's
   completion, the tick) or work (a detach or a reset releasing what is held down); never
   with the glue's table held */
#if defined(RDCU_WIN386_INPUT) || defined(RDCU_TEST_ENH_INPUT)
void    HidSourceDone(RDCUCL_HOST *host);
#else
void    OsKbdInput(const USB_KEY_EVENT *Events, ULONG Count);
#endif
void    OsMouseInput(const USB_MOUSE_EVENT *Event);

/* For every instance: the lock state (NT keyboard indicator bits,
   ULED_*) and the typematic delay and rate, given to each keyboard bound and to each bound
   later; the counts and what the pointers give. Any context but HidMouseHasWheel's (work,
   the host's setting read), no lock of the contract held */
void    HidSetLeds(ULONG NtIndicators);
void    HidSetTypematic(ULONG DelayMs, ULONG RateCps);
ULONG   HidKeyboardCount(void);
ULONG   HidMouseCount(void);
ULONG   HidMouseButtons(void);
BOOLEAN HidMouseHasWheel(void);

/* What a device's HID instances are, as the seam's USB_DEV.Function bits had them, with
   the same values: a keyboard, a pointer whose position is relative, one whose position
   is absolute. Any context, no lock of the contract held */
#define HIDSG_F_KEYBOARD    0x02UL
#define HIDSG_F_MOUSE       0x04UL
#define HIDSG_F_TABLET      0x08UL
ULONG   HidFunction(RDCU_DEV *Dev);

/* The binding's entries (rdcuclcb.h) and the row that names them, HID interfaces of every
   subclass: HidAttach takes one interface, refused RDCUCL_E_NOMEM past sixteen HID
   instances or four of one device, as the seam's tables were, else the twin's attach's
   status; HidLeaving takes the device's instances out of the glue's table before the
   twin's absence detaches them; HidDetach does the same for a host that detaches a
   device's HID instances itself (work, outside every entry; may wait). HidService and
   HidTick are the twin's for the core's class table */
RDCUCL_STATUS HidAttach(RDCU_HOST *Host, RDCU_DEV *Dev, const UCHAR *If, const UCHAR *End);
void    HidLeaving(RDCU_DEV *Dev);
void    HidDetach(RDCU_DEV *Dev);
void    HidService(void);
void    HidTick(void);
extern const RDCUCL_CB_ROW HidRow;                  /* rdcuhdsg.c */

/* A port reset of the device a host asks, through its first HID instance (RdcuClChReset):
   every instance of the device runs its reset entries, the device's other functions
   theirs. RDCUCL_OK; RDCUCL_E_PARAM with no HID instance on it; else the reset's status.
   Work, outside every entry. May wait */
RDCUCL_STATUS HidResetDevice(RDCU_DEV *Dev);

#endif
