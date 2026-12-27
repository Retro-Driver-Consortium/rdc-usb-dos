/* The figures of the diagnostic images (RDCU_TEST_TRANSFER) alone, record 0010, section
 * 22.7: a unit that includes this has each of its sections with interrupts off timed.
 * RdcuSvcCtlLock is among them, so what a controller core or a class core does under its
 * lock is timed too. Not timed: the pinned helpers' own sections, the clock's in
 * src/win386/rdcuvtim.c, and what VMM, VTD, VPICD and other drivers do. */
#ifndef RDCUVFIG_H
#define RDCUVFIG_H
u32 rdcu_if_save(void);
void rdcu_if_restore(u32 flags);
u32 rdcu_if_lock(void);
void rdcu_if_unlock(u32 flags);
/* An entry that comes with interrupts off: VPICD's hardware procedure. */
void rdcu_if_enter(void);
void rdcu_if_leave(void);

#undef cpu_save_cli
#undef cpu_restore
#define cpu_save_cli rdcu_if_save
#define cpu_restore rdcu_if_restore
#define rdcv_lock rdcu_if_lock
#define rdcv_unlock rdcu_if_unlock
#endif
