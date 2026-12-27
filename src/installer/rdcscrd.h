/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The DOS side of rdcscr.h (rdcscrd.c). The same file is in rdc-winhid and
   rdc-usb-dos. */
#ifndef RDCSCRD_H
#define RDCSCRD_H

#include "rdcscr.h"

/* 1 when the screens are up: keyboard and screen are the console, the
   display is in an 80 column text mode or can be set to one, and there is
   memory for them. 0 leaves everything as it was. */
int scrd_start(const char *title);
/* The screen cleared, the cursor and the mode as they were. */
void scrd_stop(void);
void scrd_wait_quiet(void);      /* returns once the keyboard has been silent */
/* The display as it was, for another program's screen, and back. */
void scrd_suspend(void);
void scrd_resume(void);
/* The screen is put away before DOS's critical error prompt, where the
   program leaves that prompt to DOS. */
void scrd_hook_critical(void);
/* Keys typed before this are dropped. */
void scrd_flush_keys(void);

#endif
