/* The USB disks and CD drives inside Windows: DOS's device requests, INT 13h calls
   and the CD device's requests forwarded from the resident part (design record 0010, sections 9 and 21). */
#ifndef RDCUVDSK_H
#define RDCUVDSK_H

#include "rdcuho.h"

struct blkdev;

/* What the resident stubs push before the far call (rdcudos.asm, rdcui13.inc, rdcucall.inc). */
enum { RDCU_VDISK_DOS, RDCU_VDISK_BIOS, RDCU_VDISK_CD, RDCU_VDISK_API };

/* One request's bound. One command of the storage core ends within 5 s for
   its command block, 20 s for its data and 20 s for its status, then its
   recovery (rdc-usb-function-drivers, rdcumsco.c); a second try after that is
   given up. */
#define RDCU_DISK_MS 60000UL
/* A machine's end waits this long for its parts to let go, no longer: Windows stands meanwhile.
   It can come with interrupts off (read so on Windows 3.1): VTD's time then stands after one
   timer period, no timed wait of the work stack ends, and a request behind one is not taken
   until Windows runs on. Past the bound the parts are told at the work stack's next pass all
   the same. A part's memory in that machine stays locked until then. */
#define RDCU_GONE_MS 2000UL
/* A disk DOS had is served as soon as it is back at its place. One that is not is
   waited for until nothing has come or gone for the first of these, with no pass
   later than the second, and at most for the third. */
#define RDCU_SETTLE_MS 2000UL
#define RDCU_SETTLE_GAP_MS 500UL
#define RDCU_RETURN_MS 15000UL
/* a BIOS disk matched later than this may have been out and back unseen: not kept */
#define RDCU_KEEP_MS 5000UL
/* The disks' caches written at the stop. */
#define RDCU_FLUSH_MS 30000UL

/* The offer's rows (rdcuvxd.c), taken at Device_Init. */
extern RDHO_TABLES rdcu_offered;

/* src/vxd/rdcuvdsk.c */
int rdcu_vdisk_prepare(volatile RDHO_BLOCK *block, void *control, RDCU_U32 linear);
void rdcu_vdisk_open(void);             /* Init_Complete, with the offer Running */
void rdcu_vdisk_service(void);          /* work stack, each pass */
int rdcu_vdisk_pending(void);
int rdcu_vdisk_given_up(void);
/* Sys_VM_Terminate; 1: every cache written; 2: only disks that are gone missed theirs; 0: a cache
   was not written */
int rdcu_vdisk_flush(void);
void rdcu_vdisk_close(void);            /* any context, waits for nothing */
void rdcu_vdisk_vm_gone(RDCU_U32 vm);   /* VM_Not_Executeable */
void rdcu_vdisk_fatal(void);            /* System_Exit with no ordered stop before it */

/* The block layer over the storage core (src/vxd/rdcuvsto.c, in rdcustor.c).
   Work stack, but for adopt, open and close. */
int rdcu_vsto_adopt(volatile RDHO_BLOCK *block, void *control, RDCU_U32 linear);
void rdcu_vsto_open(void);
void rdcu_vsto_watch(void);
int rdcu_vsto_awaited(int bios, unsigned index);
void rdcu_vsto_dos(RDCU_U8 *packet, void *data);
unsigned rdcu_vsto_bios(unsigned disk, int write, RDCU_U32 lba, RDCU_U32 sectors, void *data);
unsigned rdcu_vsto_bios_count(void);
int rdcu_vsto_cd_awaited(unsigned unit);
/* A request of the CD device. untold: a medium change may have been asked for by a
   caller that never had the answer. */
void rdcu_vsto_cd(RDCU_U8 *packet, void *data, int untold);
/* The CD link's (src/common/rdcucdl.c): the unit DOS had this drive as, -1 none, or
   RDCU_CD_LATER while the units of other drives are waited for. */
#define RDCU_CD_LATER (-2)
void rdcu_vsto_nvme(struct blkdev *d, unsigned i);     /* the NVMe part's disk (rdcuvnvm.h) */
int rdcu_vsto_cd_unit(int slot, RDCU_U32 generation, RDCU_U32 key, RDCU_U32 key2);
int rdcu_vsto_flush(void);
void rdcu_vsto_close(void);
void rdcu_vsto_dropped(const RDCU_U8 *packet);     /* a DOS request never begun */
extern RDHO_LOST *rdcu_lost_told;       /* rdcuvxd.c: DOS's tables' marks */

/* src/vxd/rdcuvcls.c: where the disk of a slot is connected (rdcuplac.h), as DOS's
   rows have it. 0: not known, or the slot is past that generation. Work stack. */
int rdcu_stor_place(int slot, RDCU_U32 generation, RDCU_U32 *port, RDCU_U32 *route);
/* rdcuvsto.c: record 0046, section 9.8 */
int rdcu_vsto_hold_bot(RDCU_U32 port, RDCU_U32 route);

/* src/win386/rdcuvmm.asm */
extern RDCU_U32 __cdecl rdcu_vmm_v86_callback(void *callback);
extern void __cdecl rdcu_vmm_begin_critical(void);
extern void __cdecl rdcu_vmm_end_critical(void);
/* _LinPageLock and _LinPageUnLock of a range of linear pages; 0: not locked. */
extern int __cdecl rdcu_vmm_lin_lock(RDCU_U32 page, RDCU_U32 pages);
extern void __cdecl rdcu_vmm_lin_unlock(RDCU_U32 page, RDCU_U32 pages);
extern int __cdecl rdcu_vmm_vm_valid(RDCU_U32 vm);
extern void __cdecl rdcu_v86_call_thunk(void);
extern int __cdecl rdcu_vmm_dos_flush_here(void);       /* 1: not all written */
extern RDCU_U32 __cdecl rdcu_vmm_next_vm(RDCU_U32 vm);
/* rdcuvxd.c */
extern RDCU_U32 rdcu_win_drives;
extern RDHO_STOP *rdcu_stop_tables;
/* src/common/rdcustop.c */
void rdcu_stop_rows_use(RDHO_STOP *rows);
void rdcu_stopped_hand_over(void);
/* A VM's memory, either way. It may page, so no lock and no guard is held. */
extern void __cdecl rdcu_vm_copy(void *to, const void *from, RDCU_U32 bytes);
/* 1: the caller runs on, and its far call returns */
int __cdecl rdcu_v86_call_c(RDCU_U32 vm, RDCU_U32 *client);

#endif
