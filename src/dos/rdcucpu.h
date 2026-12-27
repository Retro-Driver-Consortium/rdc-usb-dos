/* rdcucpu.h - RDCUCORE.BIN: the types, the port I/O and the CPU helpers.

   Named rdcuhost.h until rdc-usb-core's step 10 of its record 0056 (design
   record 0002, section 4.47; question 811): the core's host contract is its
   src/include/rdcuhost.h, which the contract build of this host includes, and
   this header, found first on the image's include path, would stand in its
   place.

   Adapted from WINUSB 1.2's src/core/core.h (its types, port I/O, cpu_pause and
   cpu_features) and src/dos/platdos.c (its rdtsc and CR3 pragmas), at
   https://github.com/ages2001/WINUSB, commit 931b07fed072d1234be0c9c70c0760d43a746722;
   neither carries a notice of its own; held to them by scripts/arrival/dos-ranges.json
   (design record 0002, section 4.1). The rest of core.h, WINUSB's seam to its own core,
   is not carried (D28). */
#ifndef RDCUCPU_H
#define RDCUCPU_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;
typedef unsigned long long u64;
typedef signed char s8;
typedef signed short s16;
typedef signed long s32;
typedef signed long long s64;

#ifndef NULL
#define NULL ((void *)0)
#endif

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))


/* ---- port I/O and CPU helpers ---- */
u8 inb(u16 port);
#pragma aux inb = "in al,dx" parm [dx] value [al] modify exact [al];
u16 inw(u16 port);
#pragma aux inw = "in ax,dx" parm [dx] value [ax] modify exact [ax];
u32 inl(u16 port);
#pragma aux inl = "in eax,dx" parm [dx] value [eax] modify exact [eax];
void outb(u16 port, u8 v);
#pragma aux outb = "out dx,al" parm [dx] [al] modify exact [];
void outw(u16 port, u16 v);
#pragma aux outw = "out dx,ax" parm [dx] [ax] modify exact [];
void outl(u16 port, u32 v);
#pragma aux outl = "out dx,eax" parm [dx] [eax] modify exact [];
void cpu_pause(void);
#pragma aux cpu_pause = "db 0F3h, 90h" modify exact [];
u32 cpu_features(void);         /* CPUID 1 EDX (0 without CPUID or leaf 1: Vortex86 DX ...) */
#pragma aux cpu_features = "pushfd" "pop eax" "mov ecx,eax" "xor eax,200000h" "push eax" "popfd" "pushfd" "pop eax" \
    "push ecx" "popfd" "xor eax,ecx" "test eax,200000h" "jz n" \
    "xor eax,eax" "cpuid" "test eax,eax" "jz n" "mov eax,1" "cpuid" "mov eax,edx" "jmp x" \
    "n: xor eax,eax" "x:" value [eax] modify exact [eax ebx ecx edx];

u32 rdtsc_lo(void);
#pragma aux rdtsc_lo = 0x0F 0x31 value [eax] modify exact [eax edx];
u64 rdtsc64(void);
#pragma aux rdtsc64 = 0x0F 0x31 value [edx eax] modify exact [eax edx];
void reload_cr3(void);
#pragma aux reload_cr3 = "mov eax,cr3" "mov cr3,eax" modify exact [eax];

#endif
