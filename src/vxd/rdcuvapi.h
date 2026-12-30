/* rdcuvapi.h - the programming interface's functions the enhanced mode VxD
   answers itself: the USB tree and safe removal (design record 0010, section 24). */
#ifndef RDCUVAPI_H
#define RDCUVAPI_H

#include "rdcuho.h"

struct rdcu_apireq;

/* 1: a function answered here, whatever parts are chosen (rdcuapi.h) */
#define rdcu_vapi_fn(fn) ((fn) == RDCU_FN_INFO || ((fn) >= RDCU_FN_USBTREE && (fn) <= RDCU_FN_INPUT) || \
                          ((fn) >= RDCU_FN_DISKS && (fn) <= RDCU_FN_UNITS) || (fn) == RDCU_FN_BIOSMAP)

/* what the forwarding (rdcuvdsk.c) asks of a block: kept here, so that the function's
   number is read in this unit's header alone */
#define rdcu_vapi_core(r)       rdcu_vapi_fn((r)->fn)
#define rdcu_vapi_eject(r)      ((r)->fn == RDCU_FN_USBEJECT)
#define rdcu_vapi_info(r)       ((r)->fn == RDCU_FN_INFO)
/* the bytes written of a retlen of told: RDCU_FN_UNITS keeps the first drive above them */
#define rdcu_vapi_wrote(r, told) ((r)->fn == RDCU_FN_UNITS ? (told) & 0xFFFF : (told))

/* At each controller's class binding, and as the core presents and takes away a
   device. Work stack. */
void rdcu_vapi_hc(RDCU_HOST *host);
void rdcu_vapi_present(RDCU_HOST *host, RDCU_DEV *dev);
void rdcu_vapi_absent(RDCU_DEV *dev);

/* One call, on the work stack: r and buf the VxD's own copies, buf holding what
   the caller's held. The status; r->retlen set as rdcuapi.c sets it. */
unsigned short rdcu_vapi_call(const volatile RDHO_BLOCK *block, struct rdcu_apireq *r, void *buf);

/* in rdcu_vapi_look's drives: the device has a CD or DVD unit, whose files opened
   through DOS's CD extensions the file tables do not show */
#define RDCU_VAPI_UNTOLD        0x80000000UL

/* RDCU_FN_USBEJECT's first look, on the work stack: the device whose id is id.
   RDCU_E_OK: a storage device, *drives a bit for each drive letter of it (bit 0
   A:) and *gen what rdcu_vapi_call's arg2 must give back; RDCU_E_NODEV,
   RDCU_E_BADFN; RDCU_E_DENIED: a BIOS disk the driver serves is on it. */
unsigned short rdcu_vapi_look(u32 id, u32 *drives, u32 *gen);
void rdcu_vapi_unheard(void);

#endif
