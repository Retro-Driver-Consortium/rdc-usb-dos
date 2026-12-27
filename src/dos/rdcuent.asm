; rdcuent.asm - the header of RDCUCORE.BIN (a flat binary linked at 80004000h)
;
; Adapted from WINUSB 1.2's src/dos/dosent.asm (https://github.com/ages2001/WINUSB,
; commit 931b07fed072d1234be0c9c70c0760d43a746722), which carries no notice of its own;
; held to it by scripts/arrival/dos-ranges.json. The header is of this repository's
; form, provisional (design record 0002, section 4.1; open point 5): +0 the magic, +4
; the link base, +8 the end of the file image, +12 the end of the image with its BSS
; and stack, +16 to +28 the four entries (init, self-test, timer, shut down), +32 the
; stack top, +36 the number of entries, +40 the stack's base, +44 the version of
; rdc-usb-core's host contract the image is built with (RDCU_CONTRACT, from the core's
; src/include/rdcuhost.h by scripts\build.ps1; record 0002, section 4.14), +48 the modes of
; rdcu_params it serves: 'MD' in its high half and bit n for mode n in its low half, bit 1
; RDCUDOS.SYS's and bit 2 RDCUBOOT.BIN's (rdcutest.h, RDCU_HDR_MODES; design record 0017,
; section 3). RDCUDOS.SYS reads it and checks the number of entries and the version;
; RDCUBOOT.BIN checks those and +48 as well, and refuses an image without mode 2.
        bits 32

segment _HDR public class=CODE use32 align=16
segment _BSSHEAD public class=BSS use32 align=16
segment _STKSEG public class=STACK use32 align=16
segment _ZZEND public class=ZZEND use32 align=16

extern _ent_init
extern _ent_selftest
extern _ent_timer
extern _ent_shutdown

segment _HDR
global _rdcucore_header
_rdcucore_header:
        db 'RDCI'               ; +0  magic
        dd 80004000h            ; +4  link base
        dd bss_start            ; +8  end of file image (linear)
        dd image_end            ; +12 end of image incl. bss/stack (linear)
        dd _ent_init            ; +16
        dd _ent_selftest        ; +20
        dd _ent_timer           ; +24
        dd _ent_shutdown        ; +28
        dd stack_top            ; +32
        dd 4                    ; +36 the number of entries
        dd stack_lo             ; +40 the stack's lowest address
%ifndef RDCU_CONTRACT
%error RDCU_CONTRACT (the core contract's version) is not defined: build with scripts\build.ps1
%endif
        dd RDCU_CONTRACT        ; +44 the core contract's version (record 0002, section 4.14)
        dd 4D440006h            ; +48 'MD', modes 1 and 2 (rdcutest.h, RDCU_HDR_MODES)
        dd 32504452h            ; +52 'RDP2': the init entry's parameters' mark (rdcutest.h, RDCU_PARAMS_MAGIC)

%include "rdcupin.inc"
%include "rdcupkg.inc"
        db RDCU_PIN_BYTES
        db RDCU_PACKAGE_BYTES

segment _BSSHEAD
bss_start:

segment _STKSEG
stack_lo:
        resb 24576
stack_top:

segment _ZZEND
image_end:
