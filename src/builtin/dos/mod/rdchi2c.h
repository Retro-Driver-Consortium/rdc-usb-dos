/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHI2C_H
#define RDCHI2C_H

#include "winmod.h"
#undef PLAT_MOD_IF_MINOR
#include "rdchmod11.h"
#include "rdchpeer.h"

extern const volatile struct rdch_mod_caps *rdch_mod_caps_import;
extern const volatile struct rdch_mod_peer_slot *rdch_mod_peer_import;
extern void (PLATMOD_CALL *rdch_mod_log_import)(const char *, ...);
extern void (PLATMOD_CALL *rdch_mod_pointer_import)(unsigned char, int,
    unsigned short, unsigned short, signed char, signed char, unsigned char);

extern void (PLATMOD_CALL *rdch_mod_key_import)(unsigned char, unsigned short, unsigned char);

int PLATMOD_CALL rdch_mod_init(void);
void PLATMOD_CALL rdch_mod_poll(void);
void PLATMOD_CALL rdch_mod_shutdown(void);
void PLATMOD_CALL rdch_mod_resume(void);
void rdch_mod_client_start(void);
void rdch_mod_client_stop(void);
void rdch_mod_client_poll(const unsigned char *);
const struct rdch_peer_lock *rdch_mod_lock_state(void);
void rdch_mod_mouse_abs(unsigned, int, int, int, int, int);
unsigned rdch_mod_record(uint32_t, uint32_t, uint32_t, uint32_t,
                     uint32_t, uint32_t, uint32_t, uint32_t);
void rdch_mod_snapshot(unsigned, const unsigned char *, unsigned);
void rdch_mod_device_snapshot(unsigned, const unsigned char *, uint32_t, uint32_t);
int rdch_mod_owner_held(uint32_t);
void plat_mouse(int, int, int, int, int);
void plat_mouse_abs(int, int, int, int, int);

#ifdef RDCH_MOD_TEST
volatile struct rdch_peer_block *rdch_mod_test_map(uint32_t);
void rdch_mod_test_slot_read(void);
void rdch_mod_test_copy(void);
void rdch_mod_test_lock_copy(void);
extern uint32_t rdch_mod_test_ticks;
#endif

#endif
