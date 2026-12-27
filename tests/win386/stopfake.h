/* The processor model of stopmod.c for the host units it links. */
#ifndef RDCVCPU_H
#define RDCVCPU_H
#include "rdcvlib.h"

#define cpu_flags sf_flags
#define cpu_save_cli sf_save_cli
#define cpu_restore sf_restore
#define inb sf_inb
#define inw sf_inw
#define inl sf_inl
#define outb sf_outb
#define outw sf_outw
#define outl sf_outl
#define cpu_tsc sf_tsc
u32 cpu_flags(void);
u32 cpu_save_cli(void);
void cpu_restore(u32 flags);
u8 inb(u16 port);
u16 inw(u16 port);
u32 inl(u16 port);
void outb(u16 port, u8 value);
void outw(u16 port, u16 value);
void outl(u16 port, u32 value);
void cpu_tsc(u32 *t);

#endif
