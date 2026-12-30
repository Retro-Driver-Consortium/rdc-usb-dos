/* SPDX-License-Identifier: GPL-2.0-or-later */
/* rdculav.h - RDCULAP.386's own interfaces (design record 0060). */
#ifndef RDCULAV_H
#define RDCULAV_H

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

/* The entry for RDCUMOUS.DRV (section 9; the same numbers stand in rdcumous.asm). */
#define LAP_VERSION     0x0100
#define LAP_ABI         1
#define LAP_FROM_PAD    8       /* DI bit 3: the pad's port is ours */
#define LAP_MSG_READY   2
#define LAP_MSG_LOST    4
#define LAP_ENH_ID      0x6D40  /* RDCUENH.386 */

/* RDCULAP.SYS's control block, at its installation answer's ES:DI (rdculap.asm). */
#define LAP_FLAGS       12
#define LAP_PAD         0x00040000UL    /* CBF_PADENH: a pad for this driver, ours at 1605h */
#define LAP_NOSTICK     0x00080000UL    /* /NOSTICKSCROLL */
#define LAP_I2CKBD      0x08000000UL    /* CBF_I2CKBD: a keyboard on I2C is typed there (record 0061) */
#define LAP_NOTE        108             /* 'LV01', then the offset of its owed AEh in its segment */
#define LAP_NOTE_MARK   0x3130564CUL
#define LAP_OPTIONS     20
#define LAP_NOI2C       0x80000000UL    /* /NOI2C */
#define LAP_OPTS2       2046

/* rdc-winhid's kbc.c */
extern u8 kbc_no_capture, kbc_host_ccb;
extern int ps2_relative_restart_due(void);

/* rdculavt.c: the timer chip's channel 0 */
#define LAP_CLOCKS_MS   1193UL
int lap_clock_init(void);
u32 lap_clock(void);
void lap_stall(u32 us);

/* rdculavd.c: the DOS sessions */
int lap_dos_init(void);
void lap_dos_create(u32 vm);
void lap_dos_end(u32 vm);
void lap_dos_bios_call(u32 vm, const struct crs *client);
void lap_dos_find_int33(u16 segment, u16 offset);
void lap_dos_post(u32 vm, int dx, int dy, int dz, unsigned buttons);
int lap_dos_waits(void);
void lap_dos_wake(void);
void __cdecl lap_dos_event(u32 vm, struct crs *client);

/* rdculavi.c: HID over I2C. poll, stop and the calls behind them in the System VM alone */
int lap_i2c_start(u32 vm, u32 version, u32 caps);       /* 1: served */
int lap_i2c_serving(void);
int lap_i2c_stop_pending(void);
void lap_i2c_poll(void);
void lap_i2c_read(void);
void lap_i2c_close(void);
void lap_i2c_stop(void);
void lap_i2c_exit(void);
void lap_i2c_again(void);               /* the end of a suspend */
void lap_i2c_mouse(int x, int y, int dz, int dw, int buttons);          /* rdculavh.c */
void lap_i2c_mouse_abs(int x, int y, int dz, int dw, int buttons);

/* rdculavy.c: a keyboard among them */
void lap_keys_start(int on);
int lap_keys_wanted(void);
int lap_keys_wait(void);                /* keys VKD has not taken yet */
void lap_keys_send(void);
void lap_keys_lights(void);
void lap_keys_ended(u32 vm);            /* a machine ends, and a call made in it does not come back */
int lap_keys_held(void);                /* VKD has not come back from one */
void lap_keys_leave(u32 vm);

/* rdculave.asm */
extern u32 __cdecl lap_kbd_owner(void);
extern unsigned __cdecl lap_force_keys(const u8 *codes, u32 count);     /* the codes not taken */
extern void __cdecl lap_let_in(void);           /* STI, two NOP, CLI */
extern void __cdecl lap_timer_thunk(void);
extern u32 __cdecl lap_queue_event(u32 vm);
extern int __cdecl lap_install_idle(void);
extern int __cdecl lap_irq_busy(u32 irq);
extern u32 __cdecl vmd_mouse_owner(void);
extern void __cdecl vmm_save_client(struct crs *saved, struct crs *client);
extern void __cdecl vmm_restore_client(struct crs *saved, struct crs *client);
extern void __cdecl lap_begin_pm(struct crs *client);
extern void __cdecl lap_begin_v86(struct crs *client);
extern void __cdecl lap_exec_int(u32 number, struct crs *client);
extern void __cdecl lap_call_far(u32 seg, u32 off, struct crs *client);
extern u32 __cdecl plat_get_version(u32 *caps);

#endif
