/* SPDX-License-Identifier: GPL-2.0-or-later */
/* rdculavp.c - RDCULAP.386 in place of rdc-winhid's src/core/ps2/elan.c and alps.c: the DOS
   driver hands over a Synaptics pad only, so the other families would be probed for
   nothing. Adapted from its src/vxd/s4pads.c (docs/legal-provenance.md). */
#include "ps2priv.h"

int Ps2Elantech(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx)
{
    (void)P; (void)Io; (void)Out; (void)Ctx;
    return PS2PAD_NONE;
}

int Ps2Alps(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx)
{
    (void)P; (void)Io; (void)Out; (void)Ctx;
    return PS2PAD_NONE;
}

BOOLEAN Ps2ElanPacket(PS2PAD *P)
{
    (void)P;
    return FALSE;
}

void Ps2AlpsV2(PS2PAD *P)
{
    (void)P;
}

BOOLEAN Ps2AlpsV2Guest(const PS2PAD *P)
{
    (void)P;
    return FALSE;
}

BOOLEAN Ps2AlpsV2Pass(const PS2PAD_IO *Io, UCHAR Scale)
{
    (void)Io; (void)Scale;
    return FALSE;
}
