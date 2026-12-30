; lapkbc.asm - the loader's side as record 0058 has it, around rdculapk.inc and
; rdculapj.inc, for the model of lapkbc.py. Test code, not a driver of this project;
; written new in rdc-usb-dos.
        cpu 386
        bits 16
        org 0

; INT 08h: the BIOS's handler has ended the interrupt before the hook goes on
int08:  push ax
        mov al, 20h
        out 20h, al
        pop ax
        call kbw_tick
        iret

int09:  pushf
        push cs
        call .bios
        call kbw_key
        iret
.bios:  jmp far [cs:old09]
old09:  dd 0

int74:  call kbw_irq12
        jc .done
        jz .chain
        call reader
.done:  iret
.chain: jmp far [cs:old74]
old74:  dd 0

; the loader's reader, as the arriving handler reads
reader: push ax
        in al, 64h
        and al, 21h
        cmp al, 21h
        jne .none
        in al, 60h
        call kbw_taken
.none:  mov al, 20h
        out 0A0h, al
        out 20h, al
        pop ax
        ret

%include "rdculapk.inc"
%include "rdculapj.inc"

; the clock of rdculapt.inc, answered by the model
clk_begin:
        ret
clk_step:
        ret
image_end:
