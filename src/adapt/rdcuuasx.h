/* The DOS wrappers for the pinned UAS engine and unit core.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCU_UASX_H
#define RDCU_UASX_H

#include "rdcumsun.h"

PVOID RdcuUasOwnAlloc(ULONG size);
void RdcuUasOwnFree(PVOID p);
void RdcuUasUnitProbeBegin(RDCUCL_INST *inst);
/* TRUE when recovery abandoned the probe while the device was present. */
BOOLEAN RdcuUasUnitProbeEnd(RDCUCL_INST *inst);

ULONG RdcuMsXportLun(const RDCUMS_XPORT *transport, UCHAR unit);

BOOLEAN RdcuMsHasStandingUnit(const RDCUMS_INST *inst);

RDCUCL_STATUS RdcuMsAttachUsbOver(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG ifn,
                                const UCHAR *descriptor, const RDCUMS_XPORT *transport,
                                RDCUMS_INST **inst);

#endif
