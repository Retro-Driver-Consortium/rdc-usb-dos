; rdcubhl.inc - the NASM mirror of src/include/rdcubhl.h: the link block of the
; hand-over to the Windows 9x boot VxD (RDCU_MSBV_DOSCLAIM; design record 0051,
; section 6.1). scripts/check-bhl.py compares every size and offset here with the
; C text; a change is made in both files together. Written new in rdc-usb-dos.
%ifndef RDCUBHL_INC
%define RDCUBHL_INC

RDCU_MSBV_VERSION3              equ 3
RDCU_MSBV_KIND_UHCI             equ 1
RDCU_MSBV_KIND_OHCI             equ 2
RDCU_MSBV_KIND_EHCI             equ 3
RDCU_MSBV_KIND_XHCI             equ 4

RDCU_BHL_INFO                   equ 0
RDCU_BHL_TAKE                   equ 1
RDCU_BHL_OK                     equ 0
RDCU_BHL_NONE                   equ 2
RDCU_BHL_REFUSED                equ 3

RDCU_MSBV_DOSCLAIM_SIGNATURE    equ 42434452h
RDCU_MSBV_DOSCLAIM_FUNCS        equ 8
RDCU_MSBV_DOSCLAIM_DISKS        equ 8
RDCU_MSBV_DOSCLAIM_FWBYTES      equ 56

RDCU_MSBV_DOS_NONE              equ 0
RDCU_MSBV_DOS_OFFERED           equ 1
RDCU_MSBV_DOS_TAKEN             equ 2
RDCU_MSBV_DOS_DONE              equ 3

RDCU_MSBV_DOSCTL_RUNNING        equ 1
RDCU_MSBV_DOSCTL_HALTED         equ 2

RDCU_MSBV_DOSF_FIRMWARE         equ 01h
RDCU_MSBV_DOSF_BOOTPATH         equ 02h
RDCU_MSBV_DOSF_COMPANION        equ 04h

RDCU_MSBV_DOSOUT_NONE           equ 0
RDCU_MSBV_DOSOUT_FIRMWARE       equ 1
RDCU_MSBV_DOSOUT_HALTED         equ 2
RDCU_MSBV_DOSOUT_UNPROVEN       equ 3

RDCU_MSBV_DOSD_BOOT             equ 01h

struc RDCU_MSBV_DOSFUNC
.IdBus:             resb 1
.IdDevice:          resb 1
.IdFunction:        resb 1
.IdReserved:        resb 1
.IdVendor:          resw 1
.IdProduct:         resw 1
.Kind:              resd 1
.Group:             resd 1
.State:             resd 1
.Flags:             resd 1
.Outcome:           resd 1
.Reserved:          resd 1
.Firmware:          resb RDCU_MSBV_DOSCLAIM_FWBYTES
endstruc

struc RDCU_MSBV_DOSDISK
.Bios:              resd 1
.Func:              resd 1
.Flags:             resd 1
.Lun:               resd 1
.Path:              resb 8
.SectorsLow:        resd 1
.SectorsHigh:       resd 1
.BytesPerSector:    resd 1
.Cylinders:         resd 1
.Heads:             resd 1
.SectorsPerTrack:   resd 1
.Identity:          resd 1
.MatchCrc:          resd 1
.MatchSectors:      resd 1
.Reserved:          resd 1
endstruc

struc RDCU_MSBV_DOSCLAIM
.Signature:         resd 1
.Version:           resd 1
.Size:              resd 1
.State:             resd 1
.Session:           resd 1
.Generation:        resd 1
.Contract:          resd 1
.FuncCount:         resd 1
.DiskCount:         resd 1
.Reserved:          resd 3
.Funcs:             resb RDCU_MSBV_DOSFUNC_size * RDCU_MSBV_DOSCLAIM_FUNCS
.Disks:             resb RDCU_MSBV_DOSDISK_size * RDCU_MSBV_DOSCLAIM_DISKS
endstruc

%if RDCU_MSBV_DOSFUNC_size != 88 || RDCU_MSBV_DOSDISK_size != 64 || RDCU_MSBV_DOSCLAIM_size != 1264
%error "the link block's mirror differs from record 0051, section 6.1"
%endif

%endif
