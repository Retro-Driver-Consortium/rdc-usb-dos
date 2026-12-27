/* bhlsize.c - every size, offset and value of the link block's C text (design
   record 0051, section 6.1), one a line, for scripts/check-bhl.py.

   Test code, not a driver of this project; written new in rdc-usb-dos. Built
   with this repository's src/include/rdcubhl.h, or with -DRDCU_BHL_FD with the
   function drivers' rdcumsbl.h included first, which then defines the block.
   Each line is a NASM name of src/include/rdcubhl.inc and its number: a
   struc's field (its offset), a struc's size (NAME_size) or a constant, and
   a field's size after it, so that the check can tell a gap. */
#include <stdio.h>
#include <stddef.h>
#ifdef RDCU_BHL_FD
#include "rdcumsbl.h"
#endif
#include "rdcubhl.h"

#define F(s, f, n) printf("%s.%s %lu %lu\n", #s, n, (unsigned long)offsetof(s, f), \
                          (unsigned long)sizeof(((s *)0)->f))
#define S(s) printf("%s_size %lu\n", #s, (unsigned long)sizeof(s))
#define V(n) printf("%s %lu\n", #n, (unsigned long)(n))

int main(void)
{
    F(RDCU_MSBV_DOSFUNC, Id.Bus, "IdBus");
    F(RDCU_MSBV_DOSFUNC, Id.Device, "IdDevice");
    F(RDCU_MSBV_DOSFUNC, Id.Function, "IdFunction");
    F(RDCU_MSBV_DOSFUNC, Id.Reserved, "IdReserved");
    F(RDCU_MSBV_DOSFUNC, Id.Vendor, "IdVendor");
    F(RDCU_MSBV_DOSFUNC, Id.Product, "IdProduct");
    F(RDCU_MSBV_DOSFUNC, Kind, "Kind");
    F(RDCU_MSBV_DOSFUNC, Group, "Group");
    F(RDCU_MSBV_DOSFUNC, State, "State");
    F(RDCU_MSBV_DOSFUNC, Flags, "Flags");
    F(RDCU_MSBV_DOSFUNC, Outcome, "Outcome");
    F(RDCU_MSBV_DOSFUNC, Reserved, "Reserved");
    F(RDCU_MSBV_DOSFUNC, Firmware, "Firmware");
    S(RDCU_MSBV_DOSFUNC);
    F(RDCU_MSBV_DOSDISK, Bios, "Bios");
    F(RDCU_MSBV_DOSDISK, Func, "Func");
    F(RDCU_MSBV_DOSDISK, Flags, "Flags");
    F(RDCU_MSBV_DOSDISK, Lun, "Lun");
    F(RDCU_MSBV_DOSDISK, Path, "Path");
    F(RDCU_MSBV_DOSDISK, SectorsLow, "SectorsLow");
    F(RDCU_MSBV_DOSDISK, SectorsHigh, "SectorsHigh");
    F(RDCU_MSBV_DOSDISK, BytesPerSector, "BytesPerSector");
    F(RDCU_MSBV_DOSDISK, Cylinders, "Cylinders");
    F(RDCU_MSBV_DOSDISK, Heads, "Heads");
    F(RDCU_MSBV_DOSDISK, SectorsPerTrack, "SectorsPerTrack");
    F(RDCU_MSBV_DOSDISK, Identity, "Identity");
    F(RDCU_MSBV_DOSDISK, MatchCrc, "MatchCrc");
    F(RDCU_MSBV_DOSDISK, MatchSectors, "MatchSectors");
    F(RDCU_MSBV_DOSDISK, Reserved, "Reserved");
    S(RDCU_MSBV_DOSDISK);
    F(RDCU_MSBV_DOSCLAIM, Signature, "Signature");
    F(RDCU_MSBV_DOSCLAIM, Version, "Version");
    F(RDCU_MSBV_DOSCLAIM, Size, "Size");
    F(RDCU_MSBV_DOSCLAIM, State, "State");
    F(RDCU_MSBV_DOSCLAIM, Session, "Session");
    F(RDCU_MSBV_DOSCLAIM, Generation, "Generation");
    F(RDCU_MSBV_DOSCLAIM, Contract, "Contract");
    F(RDCU_MSBV_DOSCLAIM, FuncCount, "FuncCount");
    F(RDCU_MSBV_DOSCLAIM, DiskCount, "DiskCount");
    F(RDCU_MSBV_DOSCLAIM, Reserved, "Reserved");
    F(RDCU_MSBV_DOSCLAIM, Funcs, "Funcs");
    F(RDCU_MSBV_DOSCLAIM, Disks, "Disks");
    S(RDCU_MSBV_DOSCLAIM);
    V(RDCU_MSBV_VERSION3);
    V(RDCU_MSBV_KIND_UHCI);
    V(RDCU_MSBV_KIND_OHCI);
    V(RDCU_MSBV_KIND_EHCI);
    V(RDCU_MSBV_KIND_XHCI);
    V(RDCU_MSBV_DOSCLAIM_SIGNATURE);
    V(RDCU_MSBV_DOSCLAIM_FUNCS);
    V(RDCU_MSBV_DOSCLAIM_DISKS);
    V(RDCU_MSBV_DOSCLAIM_FWBYTES);
    V(RDCU_MSBV_DOS_NONE);
    V(RDCU_MSBV_DOS_OFFERED);
    V(RDCU_MSBV_DOS_TAKEN);
    V(RDCU_MSBV_DOS_DONE);
    V(RDCU_MSBV_DOSCTL_RUNNING);
    V(RDCU_MSBV_DOSCTL_HALTED);
    V(RDCU_MSBV_DOSF_FIRMWARE);
    V(RDCU_MSBV_DOSF_BOOTPATH);
    V(RDCU_MSBV_DOSF_COMPANION);
    V(RDCU_MSBV_DOSOUT_NONE);
    V(RDCU_MSBV_DOSOUT_FIRMWARE);
    V(RDCU_MSBV_DOSOUT_HALTED);
    V(RDCU_MSBV_DOSOUT_UNPROVEN);
    V(RDCU_MSBV_DOSD_BOOT);
    V(RDCU_BHL_INFO);
    V(RDCU_BHL_TAKE);
    V(RDCU_BHL_OK);
    V(RDCU_BHL_NONE);
    V(RDCU_BHL_REFUSED);
    return 0;
}
