/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCULAPIS_H
#define RDCULAPIS_H

#include <stdint.h>
#include "calib.h"
#include "touchhost.h"
#include "rdchcrc.h"
#include "../rdculaps.h"

/* from rdculapi.c: the settings payload with interrupts off, NULL while there is none; what it
   gave is undone by the second call, which is made only after a payload. */
volatile unsigned char *rdch_mod_settings(uint32_t *flags);
void rdch_mod_settings_end(uint32_t flags);

int lap_fit_set(unsigned i, const unsigned char *name, const unsigned char *bytes);
void lap_fits_done(void);
void lap_screen_named(const char *path, uint32_t owner, unsigned address, const unsigned char *hid);
void lap_screen_gone(const void *state);
int lap_length_bad(const unsigned char *report, unsigned room);
void lap_screen_moved(uint32_t bus, unsigned address, int failed);
void lap_screens_owed(void);
void lap_screens_poll(uint32_t tick);
void lap_screens_publish(void);

#endif
