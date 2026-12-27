/* Compile the pinned UAS engine with DOS ownership of its allocations.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuclsv.h"
#include "rdcuuasx.h"

#define RdcuClMemAlloc RdcuUasOwnAlloc
#define RdcuClMemFree  RdcuUasOwnFree
#include "rdcuasxp.c"

/* The outer storage attach still has no reset callbacks. Use the same
   recovery limit as the engine's own attach until unit discovery ends. */
void RdcuUasUnitProbeBegin(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok = RdcuClLock(inst->Host);

    inst->Attaching = TRUE;
    RdcuClUnlock(inst->Host, tok);
}

BOOLEAN RdcuUasUnitProbeEnd(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok = RdcuClLock(inst->Host);
    BOOLEAN failed = (BOOLEAN)(inst->Dead && !inst->Gone);

    inst->Attaching = FALSE;
    RdcuClUnlock(inst->Host, tok);
    return failed;
}
