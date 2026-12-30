; rdcupart.asm - the boundaries of the parts of RDCUCORE.BIN that can be left
; out of memory (design record 0055, section 6.1). Assembled once a boundary
; (-DRDCU_BOUND=n) and linked between the parts: each opens _TEXT, CONST,
; CONST2, _DATA and _BSS aligned to 4,096 bytes and names the start, so that a
; part is whole pages in each. Boundary 1 opens the Thunderbolt and USB4 part
; (part 1), 2 the sound and MIDI part (2), 3 the camera part (3), 4 the serial
; part (4), 5 the NVMe part (5), and boundary 6 ends that.
;
; Written new in rdc-usb-dos; not from WINUSB.
        bits 32

%ifndef RDCU_BOUND
%error RDCU_BOUND (the boundary's number) is not defined: build with scripts\build.ps1
%endif

%macro BOUND 3
segment %1 public class=%2 use32 align=4096
global _rdcu_bound %+ RDCU_BOUND %+ %3
_rdcu_bound %+ RDCU_BOUND %+ %3:
%endmacro

        BOUND _TEXT, CODE, text
        BOUND CONST, DATA, const
        BOUND CONST2, DATA, const2
        BOUND _DATA, DATA, data
        BOUND _BSS, BSS, bss
        resb 4                          ; wlink drops an empty aligned end of BSS: the stack
                                        ; would else begin in the part's last page

%if RDCU_BOUND = 1
; The list of the ranges a load can leave out (section 6.7, finding 6), at
; +128 of the file, right after the header: an entry is the linear start, the
; linear end, the part and the kind (0: bytes in the file; 1: zeroed memory).
extern _rdcu_bound2text
extern _rdcu_bound2const
extern _rdcu_bound2const2
extern _rdcu_bound2data
extern _rdcu_bound2bss
extern _rdcu_bound3text
extern _rdcu_bound3const
extern _rdcu_bound3const2
extern _rdcu_bound3data
extern _rdcu_bound3bss
extern _rdcu_bound4text
extern _rdcu_bound4const
extern _rdcu_bound4const2
extern _rdcu_bound4data
extern _rdcu_bound4bss
extern _rdcu_bound5text
extern _rdcu_bound5const
extern _rdcu_bound5const2
extern _rdcu_bound5data
extern _rdcu_bound5bss
extern _rdcu_bound6text
extern _rdcu_bound6const
extern _rdcu_bound6const2
extern _rdcu_bound6data
extern _rdcu_bound6bss
segment _HDR public class=CODE use32 align=16
global _rdcu_part_list
_rdcu_part_list:
        dd _rdcu_bound1text, _rdcu_bound2text, 1, 0
        dd _rdcu_bound2text, _rdcu_bound3text, 2, 0
        dd _rdcu_bound3text, _rdcu_bound4text, 3, 0
        dd _rdcu_bound4text, _rdcu_bound5text, 4, 0
        dd _rdcu_bound5text, _rdcu_bound6text, 5, 0
        dd _rdcu_bound1const, _rdcu_bound2const, 1, 0
        dd _rdcu_bound2const, _rdcu_bound3const, 2, 0
        dd _rdcu_bound3const, _rdcu_bound4const, 3, 0
        dd _rdcu_bound4const, _rdcu_bound5const, 4, 0
        dd _rdcu_bound5const, _rdcu_bound6const, 5, 0
        dd _rdcu_bound1const2, _rdcu_bound2const2, 1, 0
        dd _rdcu_bound2const2, _rdcu_bound3const2, 2, 0
        dd _rdcu_bound3const2, _rdcu_bound4const2, 3, 0
        dd _rdcu_bound4const2, _rdcu_bound5const2, 4, 0
        dd _rdcu_bound5const2, _rdcu_bound6const2, 5, 0
        dd _rdcu_bound1data, _rdcu_bound2data, 1, 0
        dd _rdcu_bound2data, _rdcu_bound3data, 2, 0
        dd _rdcu_bound3data, _rdcu_bound4data, 3, 0
        dd _rdcu_bound4data, _rdcu_bound5data, 4, 0
        dd _rdcu_bound5data, _rdcu_bound6data, 5, 0
        dd _rdcu_bound1bss, _rdcu_bound2bss, 1, 1
        dd _rdcu_bound2bss, _rdcu_bound3bss, 2, 1
        dd _rdcu_bound3bss, _rdcu_bound4bss, 3, 1
        dd _rdcu_bound4bss, _rdcu_bound5bss, 4, 1
        dd _rdcu_bound5bss, _rdcu_bound6bss, 5, 1

; The words that name each part's table, in the base (section 6.3): after the
; list, in the header's segment, whose pages every load has. A data segment of
; their own would be placed by the linker among the data, in the last part's
; range, and a load without that part could not read them.
extern _rdcu_tbp_part
extern _rdcu_sndp_part
extern _rdcu_camp_part
extern _rdcu_srp_part
extern _rdcu_nvp_part
global _rdcu_tbp_where
global _rdcu_sndp_where
global _rdcu_camp_where
global _rdcu_srp_where
global _rdcu_nvp_where
_rdcu_tbp_where:
        dd _rdcu_tbp_part
_rdcu_sndp_where:
        dd _rdcu_sndp_part
_rdcu_camp_where:
        dd _rdcu_camp_part
_rdcu_srp_where:
        dd _rdcu_srp_part
_rdcu_nvp_where:
        dd _rdcu_nvp_part
%endif
