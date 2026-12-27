/* Port trace sink for the host transfer model. */
#ifndef RDCVCPU_H
#define RDCVCPU_H

#define outb transfer_outb
void transfer_outb(u16 port, u8 value);
u32 cpu_save_cli(void);
void cpu_restore(u32 flags);

#endif
