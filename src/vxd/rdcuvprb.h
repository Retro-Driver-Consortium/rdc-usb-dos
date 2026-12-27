/* The probe of the enhanced mode readings (tests/dos-host/enhprobe.py), in the images built
   with --test-hold alone (never shipped) and only with hold 6 at 0040:00F0 (rdcuvexe.h). */
#ifndef RDCUVPRB_H
#define RDCUVPRB_H

#include "rdcvlib.h"

#define RDCU_PROBE 6

/* A message of a VM's life: EBX and EDX as VMM passed them. */
void rdcu_probe_vm(u32 message, u32 vm, u32 edx);
/* A device request, an INT 13h read or a CD request about to be waited for. A read (command
   04h, which the callers for INT 13h and the CD give too, with no client) of a VM that set
   0040:00F1 is marked with that number, waits 0040:00F2 seconds more, and with bit 0 of
   0040:00F3 Windows is short of memory meanwhile. With bit 1 of 0040:00F3 the mark waits for a
   device request whose data goes to the 64 KB at the segment in 0040:00F4, so that no read of DOS's
   own buffers takes it; its place and bytes are told. With bit 2 the
   marked request is not held, and its caller waits a second for it alone: with a stick that takes
   longer its command is still on the bus as the caller goes on. to, bytes: 0 where the caller has none. */
void rdcu_probe_request(u32 vm, u8 *memory, const u32 *client, unsigned command, u32 to, u32 bytes);
/* A V86 call that VMM let into the critical section: told where the marked call of another VM is
   still in it. */
void rdcu_probe_enter(u32 vm);
int rdcu_probe_held(void);              /* work stack, each pass */
u32 rdcu_probe_limit(u32 ms);           /* the limit of the request about to be posted */
int rdcu_probe_flush(void);             /* rdcu_vsto_flush, its begin and its answer told */
void rdcu_probe_buttons(u32 now, u32 was);      /* a callback that gives Windows other buttons */
void rdcu_probe_drain(void);            /* the stop comes to the disks and finds a request still out */
void rdcu_probe_done(void);             /* work stack: a request ended, whoever still waits for it */
void rdcu_probe_dropped(int posted);    /* the request never ran, and will not */
void rdcu_probe_end(u32 vm, int on);    /* the callback ends; on: its VM runs on */
/* The callback's last step (src/win386/rdcuvmm.asm), told on the way it took: on, it returns the VM's
   call, 0, it leaves an ended VM's registers alone. */
void __cdecl rdcu_probe_return(u32 vm, u32 on);
void rdcu_probe_copy(void *to, const void *from, u32 bytes);
/* A request that ended well with its data in the high memory area; the first of each kind are told. */
void rdcu_probe_high(unsigned command, u32 linear);
void rdcu_probe_pump(void);             /* a pump pass ended */
/* The mouse driver's callbacks so far (src/win386/rdcuvinb.c): those that came while the System VM
   ran protected-mode code, those that came while it ran in V86 mode, inside a call of DOS or the
   BIOS, those not run, or not in protected mode, and those after which its registers or its mode were not
   what they had been. */
void rdcu_probe_mouse(const u32 counts[4]);
void rdcu_probe_diff(const u32 figures[5]);
void rdcu_probe_iopl(u32 count);
void rdcu_probe_rf(const char *name, u32 count);
/* The keys given to VKD so far: the calls from inside a global event, and those from anywhere else. */
void rdcu_probe_keys(const u32 counts[2]);

/* src/win386/rdcuvmm.asm: the critical section's owner, *claims 0 without one. */
extern u32 __cdecl rdcu_vmm_critical_owner(u32 *claims);
extern u32 __cdecl rdcu_vmm_free_pages(void);

#endif
