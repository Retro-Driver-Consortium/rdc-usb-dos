/* Windows 3.0's clock for the pinned helpers, record 0010, sections 6.2 and 22.7.
   The Windows 3.1x image links the helpers' own wrappers instead. */
#include "rdcvlib.h"
#include "rdcvcpu.h"

#if RDCU_VMM_TARGET != 0x0300
#error This unit is for Windows 3.0 only.
#endif

extern u32 __cdecl rdcu_vmm_time(void);

/* Get_System_Time, which may lose a timer period while interrupts are off, never
   answered as going back: the differences taken of it are unsigned. */
u32 __cdecl vmm_system_time(void)
{
    static u32 last;
    u32 flags = cpu_save_cli(), now = rdcu_vmm_time();

    if ((s32)(now - last) > 0)
        last = now;
    now = last;
    cpu_restore(flags);
    return now;
}

/* Windows 3.0's VTD has no VTD_Get_Real_Time. The helpers name it, and do not call it
   once they chose Get_System_Time. */
u32 __cdecl vtd_real_time(void)
{
    return vmm_system_time();
}
