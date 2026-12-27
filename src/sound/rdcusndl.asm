; rdcusndl.asm - the library entry and WEP of RDCUSND.DRV and RDCUBEEP.DRV
; (design record 0035, section 6, steps S5 and S6). From WINUSB 1.4-pre's
; src/win/winsndlb.asm (SHA-256
; ab4d5915449751ab385c01aa7578f3d14e0568deb843d9a494337287548e5fbb), its lines
; placed by scripts/arrival/sound-ranges.json, with a head comment of this
; repository's.
        bits 16

segment _TEXT public class=CODE align=16

; Windows calls the entry of a library once: DI = instance, DS = data segment,
; CX = heap size, ES:SI = command line. AX <> 0: loaded.
..start:
global LIBENTRY
LIBENTRY:
        mov ax, 1
        retf

global WEP
WEP:
        mov ax, 1
        retf 2
