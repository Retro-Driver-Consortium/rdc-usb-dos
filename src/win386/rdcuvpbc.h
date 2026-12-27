/*
 * rdcuvpbc.h - the callback probe's two rules on a client frame (test build only; no system
 * calls, so that tests/dos-host/prbmodel.c reads it). The includer gives u32,
 * RDCU_CLIENT_DWORDS and the CLIENT_ indices.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#define EFLAGS_IOPL 0x3000UL
#define EFLAGS_RF 0x10000UL
#define EFLAGS_VM 0x20000UL

/* 1 where the only thing that differs after a callback is EFLAGS.RF, cleared or set, the mode
   the same: it is counted apart. RF together with anything else that is compared is not this
   case. Compared is every dword of the frame but the reserved and error ones (CLIENT_RES,
   CLIENT_ERROR), here and in the rule below. */
static int rdcu_probe_rf_alone(const u32 *before, const u32 *after, u32 mode_before, u32 mode_after)
{
    unsigned i;

    if (mode_before != mode_after)
        return 0;
    for (i = 0; i < RDCU_CLIENT_DWORDS; ++i) {
        if (i == CLIENT_RES || i == CLIENT_ERROR)
            continue;
        if ((before[i] ^ after[i]) != (i == CLIENT_EFLAGS ? EFLAGS_RF : 0))
            return 0;
    }
    return 1;
}

/* 1 where the only thing that differs after a callback is a V86 client's saved IOPL, 0 before
   and 3 after: the mode V86 before and after, every other register and flag equal. RF cleared
   may come with the raise: the two together give 1, and the probe logs that callback as CBIOPL
   alone. RF set beside the raise, IOPL lowered, or IOPL changed in protected mode, is 0. */
static int rdcu_probe_iopl_only(const u32 *before, const u32 *after, u32 mode_before, u32 mode_after)
{
    unsigned i;
    int raised = 0;

    if (mode_before || mode_after)
        return 0;
    for (i = 0; i < RDCU_CLIENT_DWORDS; ++i) {
        u32 differs = before[i] ^ after[i];

        if (i == CLIENT_RES || i == CLIENT_ERROR)
            continue;
        if (i == CLIENT_EFLAGS) {
            differs &= ~(before[i] & EFLAGS_RF);
            if ((before[i] & EFLAGS_VM) && !(before[i] & EFLAGS_IOPL) && (after[i] & EFLAGS_IOPL) == EFLAGS_IOPL) {
                differs &= ~EFLAGS_IOPL;
                raised = 1;
            }
        }
        if (differs)
            return 0;
    }
    return raised;
}
