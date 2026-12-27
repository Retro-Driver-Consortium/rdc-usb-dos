; btguest.asm - RDCUBTT.386, a test client of the VxD with device id 3D34h
; (design record 0054, section 9). Test code: built by build-win386.py --bt-any
; alone, never shipped. Loaded by device= in [386Enh] beside RDCUBTB.386, over
; an enhanced mode driver built to keep any device (RDCU_BT_TEST_ANY), so that a
; device the emulator has stands for the controller (usb-serial: bulk IN and OUT
; and control requests; usb-rtl8821cu: interrupt IN and stalls).
;
; It claims, lists and configures the device; from the done callback (the
; driver's work stack) it makes transfers that are waited for, queues more bulk
; reads than there are buffers, cancels, aborts and resets; from its time-out
; (an event) it makes a posted write and a read that must be refused; then it
; releases, claims again and leaves reads queued for an unplug. Every step
; writes a line "BTT name value" to port E9h.
;
; Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
        bits 32

%macro VMMCALL 1
        int 20h
        dd %1
%endmacro

; a service of 3D34h: number, argument count (pushed by the caller, cdecl)
%macro BT 2
        int 20h
        dd 3D340000h + %1
%if %2
        add esp, 4 * %2
%endif
%endmacro

%macro say 2
        push eax
        push esi
        mov eax, %2
        mov esi, %%name
        call line
        pop esi
        pop eax
        jmp %%past
%%name: db %1, 0
%%past:
%endmacro

READS           equ 9           ; one more than the bridge's IN buffers
REQ             equ 72          ; bytes of a request
R_OP            equ 4
R_FUNC          equ 8
R_PIPE          equ 12
R_BUF           equ 24
R_LEN           equ 28
R_ACTUAL        equ 32
R_FLAGS         equ 36
R_STATUS        equ 40

segment _LTEXT public class=CODE use32 align=16
segment _LDATA public class=DATA use32 align=16

global RDCU_BTT_DDB
RDCU_BTT_DDB:
        dd 0
        dw 030Ah
        dw 0                    ; no device id
        db 0, 1
        dw 0
        db 'RDCUBTT '
        dd 80000000h
        dd Control
        dd 0, 0
        dd 0, 0
        dd 0
        dd 0, 0
        dd 0
        dd 0x50726576
        dd 80
        dd 0x52737631, 0x52737632, 0x52737633

client: dd 16, done, changed, 0
func:   dd 0
ticks:  dd 0
; 0 claiming, 1 configuring, 2 transferring, 3 aborting, 4 claiming again,
; 5 its reads queued for the unplug
phase:  dd 0
pipe_in:  dd 0
pipe_out: dd 0
pipe_int: dd 0
reads_back: dd 0
sel_req:  times REQ db 0
op_req:   times REQ db 0
reset_req: times REQ db 0
reads:    times REQ * READS db 0
read_buf: times 64 * READS db 0
int_req:  times REQ db 0
int_buf:  times 64 db 0
; struct rdbt_sel: cfgval, nif, rsv[2], then 16 of { ifnum, alt, cls, sub,
; proto, npipes, rsv[2], 16 of { handle, maxpkt, ep, type, interval, rsv[3] } }
sel:      times 4 + 16 * (8 + 16 * 12) db 0
desc:     times 256 db 0
funcs:    times 4 * 144 db 0
data:     times 6000 db 0
; bmRequestType, bRequest, wValue, wIndex, wLength
get_device: db 80h, 6, 0, 1, 0, 0, 18, 0
bad_out:    db 40h, 77h, 0, 0, 0, 0, 0, 0
hci_setup:  db 20h, 0, 0, 0, 0, 0, 3, 0
hci_reset:  db 3, 0Ch, 0

segment _LTEXT

; "BTT <ESI name> <EAX in hex>\n"; keeps every register
line:
        pushad
        mov ebx, eax
        mov al, 'B'
        out 0E9h, al
        mov al, 'T'
        out 0E9h, al
        out 0E9h, al
        mov al, ' '
        out 0E9h, al
.name:  mov al, [esi]
        inc esi
        test al, al
        jz .value
        out 0E9h, al
        jmp .name
.value: mov al, ' '
        out 0E9h, al
        mov ecx, 8
.hex:   rol ebx, 4
        mov al, bl
        and al, 15
        add al, '0'
        cmp al, '9'
        jbe .digit
        add al, 7
.digit: out 0E9h, al
        loop .hex
        mov al, 10
        out 0E9h, al
        popad
        ret

Control:
        cmp eax, 1              ; Device_Init
        jne .ok
        pushad
        cld
        say 'init', 0
        BT 0, 0
        say 'version', eax
        push client
        BT 14, 1
        say 'attach', eax
        call arm
        popad
.ok:    clc
        ret

arm:
        pushad
        mov eax, 1000
        mov esi, timer
        xor edx, edx
        VMMCALL 0001003Ch       ; Set_Global_Time_Out
        popad
        ret

; EDI = a request, EAX = op, EBX = pipe, ECX = buffer, EDX = length, EBP = flags
queue:
        pushad
        mov esi, edi
        push eax
        push ecx
        mov ecx, REQ / 4
        xor eax, eax
        rep stosd
        pop ecx
        pop eax
        mov dword [esi], 52514257h
        mov [esi + R_OP], eax
        mov eax, [func]
        mov [esi + R_FUNC], eax
        mov [esi + R_PIPE], ebx
        mov [esi + R_BUF], ecx
        mov [esi + R_LEN], edx
        mov [esi + R_FLAGS], ebp
        push esi
        BT 18, 1
        popad
        ret

claim:
        push dword 0
        BT 15, 1
        mov [func], eax
        ret

; lists the interfaces, reads the descriptors and asks for the configuration
configure:
        pushad
        push dword 4
        push funcs
        BT 17, 2
        say 'interfaces', eax
        movzx eax, word [funcs + 4]
        say 'vid', eax
        movzx eax, word [funcs + 6]
        say 'pid', eax
        push dword 255
        push desc
        push dword 0
        push dword 2
        push dword [func]
        BT 8, 5
        say 'config-bytes', eax
        mov al, [desc + 5]
        mov [sel], al
        mov byte [sel + 1], 1
        mov al, [funcs + 15]    ; rdbt_func.iface
        mov [sel + 4], al
        mov byte [sel + 5], 0
        mov edi, sel_req
        mov eax, 2              ; select configuration
        xor ebx, ebx
        mov ecx, sel
        mov edx, 4 + 16 * (8 + 16 * 12)
        xor ebp, ebp
        call queue
        popad
        ret

; the pipes of the selection, by kind and direction
pipes:
        pushad
        mov dword [pipe_in], 0
        mov dword [pipe_out], 0
        mov dword [pipe_int], 0
        movzx ecx, byte [sel + 4 + 5]
        say 'pipes', ecx
        mov esi, sel + 4 + 8
        jecxz .done
.one:   mov eax, [esi]
        mov bl, [esi + 6]       ; endpoint address
        mov bh, [esi + 7]       ; type
        cmp bh, 3
        jne .bulk
        mov [pipe_int], eax
        jmp .next
.bulk:  cmp bh, 2
        jne .next
        test bl, 80h
        jz .out
        mov [pipe_in], eax
        jmp .next
.out:   mov [pipe_out], eax
.next:  add esi, 12
        loop .one
.done:  popad
        ret

; control transfer: ESI = setup, ECX = length, EDI = buffer; EAX = the answer
control:
        push dword 2000
        push ecx
        push edi
        push esi
        push dword [func]
        BT 19, 5
        ret

; the waited-for transfers, from inside a callback
waited:
        pushad
        mov esi, get_device
        mov ecx, 18
        mov edi, desc
        call control
        say 'control-in', eax
        movzx eax, word [desc + 8]
        say 'control-in-vid', eax
        mov esi, bad_out
        xor ecx, ecx
        mov edi, desc
        call control
        say 'control-stall', eax
        mov esi, hci_setup
        mov ecx, 3
        mov edi, hci_reset
        call control
        say 'hci-reset', eax
        cmp dword [pipe_out], 0
        je .done
        mov ecx, 6000
        xor eax, eax
.fill:  mov [data + ecx - 1], cl
        loop .fill
        push dword 3000
        push dword 6000
        push data
        push dword [pipe_out]
        push dword [func]
        BT 30, 5
        say 'bulk-now', eax
.done:  popad
        ret

start_reads:
        pushad
        cmp dword [pipe_int], 0
        je .bulk
        mov edi, int_req
        mov eax, 1
        mov ebx, [pipe_int]
        mov ecx, int_buf
        mov edx, 16
        mov ebp, 3              ; IN, short is fine
        call queue
        say 'queued-interrupt', ebx
.bulk:  cmp dword [pipe_in], 0
        je .done
        mov dword [reads_back], 0
        xor esi, esi
.one:   imul edi, esi, REQ
        add edi, reads
        mov ecx, esi
        shl ecx, 6
        add ecx, read_buf
        mov eax, 1
        mov ebx, [pipe_in]
        mov edx, 64
        mov ebp, 3
        call queue
        inc esi
        cmp esi, READS
        jb .one
        say 'queued-reads', esi
.done:  popad
        ret

; void __stdcall done(void *ctx, struct rdbt_req *r)
done:
        pushad
        mov edi, [esp + 32 + 8]
        mov eax, edi            ; which request: 0 selection, 48h abort, 90h
        sub eax, sel_req        ; reset, D8h + 48h * n read n, 360h interrupt
        say 'done-request', eax
        mov eax, [edi + R_STATUS]
        say 'done-status', eax
        mov eax, [edi + R_ACTUAL]
        say 'done-bytes', eax
        cmp edi, sel_req
        jne .not_sel
        cmp dword [edi + R_STATUS], 0
        jne .out
        call pipes
        cmp dword [phase], 4
        je .second
        call waited
        call start_reads
        mov dword [phase], 2
        mov dword [ticks], 0
        jmp .out
.second:
        call start_reads        ; left queued for the unplug
        mov dword [phase], 5
        say 'waiting-for-unplug', 0
        jmp .out
.not_sel:
        inc dword [reads_back]
.out:   popad
        ret 8

changed:
        ret 4

timer:
        pushad
        cld
        inc dword [ticks]
        cmp dword [phase], 0
        jne .later
        call claim
        test eax, eax
        jz .again
        say 'claimed', eax
        call claim_second
        call configure
        mov dword [phase], 1
        jmp .again
.later:
        cmp dword [phase], 2
        jne .third
        cmp dword [ticks], 2    ; eight reads are with the core, one waits
        jne .events
        cmp dword [pipe_in], 0
        je .events
        mov eax, [reads_back]   ; 0: the first read is still the core's
        say 'reads-back-before-cancel', eax
        push reads              ; cancel the first
        BT 10, 1
        say 'cancelled-one', 0
        jmp .again
.events:
        cmp dword [ticks], 3
        jne .again
        ; from an event: a write is queued, a read refused
        mov esi, bad_out
        xor ecx, ecx
        mov edi, desc
        call control
        say 'event-out', eax
        mov esi, get_device
        mov ecx, 18
        mov edi, desc
        call control
        say 'event-in-refused', eax
        cmp dword [pipe_out], 0
        je .no_reset
        mov edi, reset_req
        mov eax, 4              ; reset the pipe
        mov ebx, [pipe_out]
        xor ecx, ecx
        xor edx, edx
        xor ebp, ebp
        call queue
        say 'queued-reset', 0
.no_reset:
        cmp dword [pipe_in], 0
        je .release
        mov edi, op_req
        mov eax, 5              ; abort the pipe
        mov ebx, [pipe_in]
        xor ecx, ecx
        xor edx, edx
        xor ebp, ebp
        call queue
        mov eax, [reads_back]
        say 'reads-back-before-abort', eax
        mov dword [phase], 3
        jmp .again
.third:
        cmp dword [phase], 3
        jne .again
        cmp dword [ticks], 6
        jb .again
        mov eax, [reads_back]
        say 'reads-back', eax
.release:
        push dword [func]
        BT 16, 1
        mov eax, [reads_back]
        say 'released-reads-back', eax
        push dword 18           ; its handle is dead now: -1
        push desc
        push dword 0
        push dword 1
        push dword [func]
        BT 8, 5
        say 'dead-handle', eax
        mov dword [func], 0
        ; claim again: once the pipes are closed, at a later time-out
        mov dword [phase], 4
        jmp .again
.again:
        cmp dword [phase], 4
        jne .arm
        cmp dword [func], 0
        jne .arm
        call claim
        test eax, eax
        jz .arm
        say 'claimed-again', eax
        call configure          ; its reads now wait for an unplug
.arm:   cmp dword [ticks], 120
        jae .stop
        call arm
.stop:  popad
        ret

; a second device, where there is one: claimed and given back
claim_second:
        pushad
        mov esi, [func]
        push dword 0
        BT 15, 1
        say 'second-claim', eax
        test eax, eax
        jz .done
        push eax
        BT 16, 1
.done:  mov [func], esi
        popad
        ret
