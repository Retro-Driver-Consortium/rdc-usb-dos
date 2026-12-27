/* Win32 calls used by the pinned serial vectors on Linux (0016, 13.8). */
#ifndef RDCU_SRV_WINDOWS_H
#define RDCU_SRV_WINDOWS_H

#include <stdlib.h>
#ifndef RDCU_SRV_NO_MMAP
#include <sys/mman.h>
#endif

typedef unsigned long DWORD;
#define MEM_COMMIT      0x1000
#define MEM_RESERVE     0x2000
#define PAGE_NOACCESS   0x01
#define PAGE_READWRITE  0x04

static void *VirtualAlloc(void *address, size_t bytes, DWORD flags, DWORD protection)
{
    (void)address;
    (void)flags;
    (void)protection;
#ifdef RDCU_SRV_NO_MMAP
    return malloc(bytes);
#else
    {
        void *p = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        return p == MAP_FAILED ? NULL : p;
    }
#endif
}

static int VirtualProtect(void *address, size_t bytes, DWORD protection, DWORD *old)
{
    *old = PAGE_READWRITE;
#ifdef RDCU_SRV_NO_MMAP
    (void)address;
    (void)bytes;
    (void)protection;
    return 1;
#else
    return mprotect(address, bytes, protection == PAGE_NOACCESS ? PROT_NONE : PROT_READ | PROT_WRITE) == 0;
#endif
}

#define ExitProcess exit
#endif
