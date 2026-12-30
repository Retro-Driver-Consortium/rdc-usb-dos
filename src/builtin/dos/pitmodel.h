/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pitmodel.h - what src/dos/rdcupit.c needs of its includer. rdcupit.c is compiled here
   unchanged with RDCU_PIT_MODEL, which makes it include this name instead of RDCUCORE.BIN's
   own headers; the ports are the real ones. */
#include "core.h"

#define pit_inb(p)      inb(p)
#define pit_outb(p, v)  outb(p, v)

void rdcu_log(const char *s);
void rdcu_logu(u32 v);
