/*
 * rdcubhl.h - the link block of RDCUDOS.SYS's hand-over to the Windows 9x boot
 * VxD (RDCU_MSBV_DOSCLAIM): design record 0051, section 6.1.
 *
 * The block is the bridge's: rdc-usb-function-drivers keeps its C text in its
 * src/include/rdcumsbl.h beside the bridge's table, and this file is this
 * repository's byte-compatible copy of that text, with the NASM mirror
 * src/include/rdcubhl.inc. scripts/check-bhl.py compiles this text and the
 * function drivers' (where the checkout given to it defines the block) and
 * compares every size and offset of the two and of the mirror. The layout is
 * written here once: a change goes into this file, the mirror and the
 * function drivers' text together.
 *
 * Where rdcumsbl.h is included first, its RDCU_MSBV_ID, kinds and version are
 * taken, and where it defines the block itself this file adds nothing. Where it
 * is not, the few names the block needs are defined here under the same names
 * and values, so that the DOS driver builds without that header.
 *
 * Written new in rdc-usb-dos.
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUBHL_H
#define RDCUBHL_H

#include "rdcutypes.h"

#ifndef RDCUMSBL_H
#ifndef RDCU_MSBV_VERSION3
#define RDCU_MSBV_VERSION3                3UL
#endif
#ifndef RDCU_MSBV_KIND_UHCI
#define RDCU_MSBV_KIND_UHCI               1UL
#define RDCU_MSBV_KIND_OHCI               2UL
#define RDCU_MSBV_KIND_EHCI               3UL
#define RDCU_MSBV_KIND_XHCI               4UL
#endif
#ifndef RDCU_BHL_MSBV_ID
#define RDCU_BHL_MSBV_ID
typedef struct RdcuMsbvId {
    UCHAR Bus, Device, Function, Reserved;
    USHORT Vendor, Product;
} RDCU_MSBV_ID;
#endif
#endif

/* The link's calls on INT 2Fh, AL = RDCU_AL_BOOT on the driver's multiplex id
   (rdcuapi.h): BL the operation, AX the answer. BL 2 is reserved and refused: the
   VxD's last return can be made where no V86 call is allowed, so it makes none. */
#define RDCU_BHL_INFO                     0u    /* AX 0 and ES:BX the block; AX 2 no group held */
#define RDCU_BHL_TAKE                     1u    /* EDX the caller's generation, SI the version it reads */
#define RDCU_BHL_OK                       0u
#define RDCU_BHL_NONE                     2u
#define RDCU_BHL_REFUSED                  3u

#ifndef RDCU_MSBV_DOSCLAIM_SIGNATURE

#define RDCU_MSBV_DOSCLAIM_SIGNATURE   0x42434452UL /* 'R','D','C','B' */
#define RDCU_MSBV_DOSCLAIM_FUNCS       8UL
#define RDCU_MSBV_DOSCLAIM_DISKS       8UL
#define RDCU_MSBV_DOSCLAIM_FWBYTES     56UL  /* sizeof(RDCU_BIOS_RECORD), core contract 0.25 and later */

/* RDCU_MSBV_DOSCLAIM.State */
#define RDCU_MSBV_DOS_NONE             0UL   /* nothing offered (never seen by a caller: INFO answers AX=2) */
#define RDCU_MSBV_DOS_OFFERED          1UL   /* quiesced at 1605h, group running polled, waiting for TAKE */
#define RDCU_MSBV_DOS_TAKEN            2UL   /* TAKE accepted; DOS writes no register of the group */
#define RDCU_MSBV_DOS_DONE             3UL   /* reserved: no DONE call exists */

/* RDCU_MSBV_DOSFUNC.State: the controller as DOS left it at 1605h */
#define RDCU_MSBV_DOSCTL_RUNNING       1UL   /* OS-owned (DOS took it from the firmware), running, polled, no IRQ
                                                handler installed, schedules live in the DOS driver's locked XMS
                                                pool; the VxD's core start must reset it (it never reads legacy regs) */
#define RDCU_MSBV_DOSCTL_HALTED        2UL   /* OS-owned, halted by DOS, schedules retired (outside the boot path) */

/* RDCU_MSBV_DOSFUNC.Flags */
#define RDCU_MSBV_DOSF_FIRMWARE        0x01UL /* Firmware holds RdcuCtlBiosRecord's bytes: give it as RDCU_START.Firmware */
#define RDCU_MSBV_DOSF_BOOTPATH        0x02UL /* the boot drive's device is behind this function */
#define RDCU_MSBV_DOSF_COMPANION       0x04UL /* UHCI/OHCI companion of the group's EHCI */

/* RDCU_MSBV_DOSFUNC.Outcome, reserved: the VxD leaves it 0, and DOS reads the
   controller after Windows */
#define RDCU_MSBV_DOSOUT_NONE          0UL
#define RDCU_MSBV_DOSOUT_FIRMWARE      1UL   /* returned to the firmware by its record */
#define RDCU_MSBV_DOSOUT_HALTED        2UL   /* stopped and read halted, no record used */
#define RDCU_MSBV_DOSOUT_UNPROVEN      3UL   /* left running or halt not proven: DOS leaves it off */

typedef struct RdcuMsbvDosFunc {           /* 88 bytes */
    RDCU_MSBV_ID Id;                       /*  0: bus, device, function, 0, vendor, device id */
    ULONG Kind;                            /*  8: RDCU_MSBV_KIND_* */
    ULONG Group;                           /* 12: nonzero; an EHCI and its companions share it */
    ULONG State;                           /* 16: RDCU_MSBV_DOSCTL_* */
    ULONG Flags;                           /* 20: RDCU_MSBV_DOSF_* */
    ULONG Outcome;                         /* 24: RDCU_MSBV_DOSOUT_*, reserved, 0 */
    ULONG Reserved;                        /* 28: 0 */
    UCHAR Firmware[RDCU_MSBV_DOSCLAIM_FWBYTES]; /* 32: RDCU_BIOS_RECORD as the DOS core filled it */
} RDCU_MSBV_DOSFUNC;

/* RDCU_MSBV_DOSDISK.Flags */
#define RDCU_MSBV_DOSD_BOOT            0x01UL /* the drive DOS started from */

typedef struct RdcuMsbvDosDisk {           /* 64 bytes */
    ULONG Bios;                            /*  0: BIOS number, 80h-FFh, as DOS and INT 13h see it */
    ULONG Func;                            /*  4: index into Funcs of the function it is behind */
    ULONG Flags;                           /*  8: RDCU_MSBV_DOSD_* */
    ULONG Lun;                             /* 12: logical unit */
    UCHAR Path[8];                         /* 16: root port, then each hub port, 1-based; 0 ends */
    ULONG SectorsLow, SectorsHigh;         /* 24: sector count (READ CAPACITY last LBA + 1) */
    ULONG BytesPerSector;                  /* 32: 512 for a served boot drive */
    ULONG Cylinders, Heads, SectorsPerTrack; /* 36: the CHS INT 13h 08h answers (the BIOS's own) */
    ULONG Identity;                        /* 48: storage core identity hash: vendor, product, serial, LUN */
    ULONG MatchCrc;                        /* 52: CRC-32 of the disk's first sectors, read at 1605h */
    ULONG MatchSectors;                    /* 56: how many sectors MatchCrc covers (1 to 4), from LBA 0 */
    ULONG Reserved;                        /* 60: 0 */
} RDCU_MSBV_DOSDISK;

typedef struct RdcuMsbvDosClaim {          /* 48 + 8*88 + 8*64 = 1264 bytes */
    ULONG Signature;                       /*  0: RDCU_MSBV_DOSCLAIM_SIGNATURE */
    ULONG Version;                         /*  4: RDCU_MSBV_VERSION3 */
    ULONG Size;                            /*  8: sizeof(RDCU_MSBV_DOSCLAIM) */
    ULONG State;                           /* 12: RDCU_MSBV_DOS_* */
    ULONG Session;                         /* 16: nonzero, new at each 1605h offer */
    ULONG Generation;                      /* 20: the VxD's, 0 until TAKE */
    ULONG Contract;                        /* 24: RDCU_CONTRACT_VERSION of the DOS core that filled Firmware */
    ULONG FuncCount;                       /* 28: 1..8 */
    ULONG DiskCount;                       /* 32: 1..8; exactly one with RDCU_MSBV_DOSD_BOOT */
    ULONG Reserved[3];                     /* 36: 0 */
    RDCU_MSBV_DOSFUNC Funcs[RDCU_MSBV_DOSCLAIM_FUNCS];   /*  48 */
    RDCU_MSBV_DOSDISK Disks[RDCU_MSBV_DOSCLAIM_DISKS];   /* 752 */
} RDCU_MSBV_DOSCLAIM;

RDCU_TYPES_ASSERT(MsbvDosFunc, sizeof(RDCU_MSBV_DOSFUNC) == 88);
RDCU_TYPES_ASSERT(MsbvDosDisk, sizeof(RDCU_MSBV_DOSDISK) == 64);
RDCU_TYPES_ASSERT(MsbvDosClaim, sizeof(RDCU_MSBV_DOSCLAIM) == 1264);

#endif /* RDCU_MSBV_DOSCLAIM_SIGNATURE */

#endif
