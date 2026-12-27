/* Give the pinned pump modeled interrupt flags while retaining real ESP. */
#ifndef RDCVCPU_H
#define RDCVCPU_H
#include "rdcvlib.h"

u8 inb(u16 port);
u16 inw(u16 port);
u32 inl(u16 port);
void outb(u16 port, u8 value);
void outw(u16 port, u16 value);
void outl(u16 port, u32 value);
u32 cpu_flags(void);
u32 cpu_save_cli(void);
void cpu_restore(u32 flags);
void cpu_tsc(u32 *t);
u32 cpu_esp(void);
#pragma aux cpu_esp = "mov eax,esp" value [eax] modify exact [eax];

#endif
