; RDCUMIDI.COM sends one buffered SysEx message for the A3 guest reading.
; RDCUMIDI device [length] > SYSEX.TXT   (decimal, length defaults to 300)
; See design record 0035, sections 2 and 14.4.

        bits 16
        org 100h

%include "rdcuapi.inc"

SOUND_MINOR equ 12
MAX_BYTES   equ 1024
RETRY_TICKS equ 36                       ; about two seconds at 18.2 Hz
DAY_TICKS   equ 1800B0h

start:
        cld
        mov si, 81h
        call number
        jc bad_args
        cmp ax, 255
        ja bad_args
        mov [req+RDCU_REQ_ARG0], ax
        cmp byte [si], 13
        je .fill
        call number
        jc bad_args
        cmp byte [si], 13
        jne bad_args
        cmp ax, 3
        jb bad_args
        mov [req+RDCU_REQ_BUFLEN], ax

.fill:  mov cx, [req+RDCU_REQ_BUFLEN]
        mov byte [message], 0F0h
        mov byte [message+1], 7Dh
        mov di, message+2
        sub cx, 3
        jcxz .end
        mov al, 1
.data:  stosb
        inc al
        and al, 7Fh
        loop .data
.end:   mov byte [di], 0F7h
        mov [req+RDCU_REQ_BUF+2], ds

        mov byte [mux], RDCU_MX_FIRST
.scan:  mov ah, [mux]
        mov al, RDCU_AL_CHECK
        xor bx, bx
        xor cx, cx
        push es
        int 2Fh
        cmp al, 0FFh
        jne .next
        cmp bx, RDCU_MX_BX
        jne .next
        cmp cx, RDCU_MX_CX
        jne .next
        cmp dword [es:di+RDCU_PB_SIG], 'RDCB'
        jne .next
        cmp byte [es:di+RDCU_PB_VERSION+1], RDCU_API_MAJOR
        jne .next
        cmp byte [es:di+RDCU_PB_VERSION], SOUND_MINOR
        jae .found
.next:  pop es
        inc byte [mux]
        jnz .scan
        mov ax, RDCU_E_NODEV
        jmp report

.found: pop es
        call ticks
        mov [started], eax
        mov [last], eax
.send:  mov word [req+RDCU_REQ_STATUS], 0
        mov dword [req+RDCU_REQ_RETLEN], 0
        mov dword [req+RDCU_REQ_RSV], 0
        push ds
        pop es
        mov bx, req
        mov ah, [mux]
        mov al, RDCU_AL_CALL
        int 2Fh
        cmp ax, RDCU_E_BUSY
        jne report
.wait:  call ticks
        mov edx, eax
        sub edx, [started]
        jnc .elapsed
        add edx, DAY_TICKS
.elapsed:
        cmp edx, RETRY_TICKS
        jae .timeout
        cmp eax, [last]
        je .wait
        mov [last], eax
        inc word [retries]
        jmp .send
.timeout:
        mov ax, RDCU_E_BUSY
        jmp report

bad_args:
        mov ax, RDCU_E_BADARG
report:
        mov [status], ax
        push ds
        pop es
        cld
        mov di, status_hex
        call hex_word
        mov ax, [retries]
        mov di, retries_hex
        call hex_word
        mov bx, 1                       ; stdout, redirected by the batch
        mov dx, line
        mov cx, line_end-line
        mov ah, 40h
        int 21h
        jc .failed
        cmp ax, line_end-line
        jne .failed
        cmp word [status], RDCU_E_OK
        jne .failed
        mov ax, 4C00h
        int 21h
.failed:
        mov ax, 4C01h
        int 21h

; A single 386 load avoids a torn BIOS tick count without clearing midnight.
ticks:  push es
        mov ax, 40h
        mov es, ax
        mov eax, [es:6Ch]
        pop es
        ret

; Read one decimal argument, bounded before the next digit is accepted.
number: call skip_space
        xor ax, ax
        mov cl, [si]
        sub cl, '0'
        cmp cl, 9
        ja .bad
.digit: movzx cx, cl
        imul ax, ax, 10
        add ax, cx
        cmp ax, MAX_BYTES
        ja .bad
        inc si
        mov cl, [si]
        sub cl, '0'
        cmp cl, 9
        jbe .digit
        call skip_space
        clc
        ret
.bad:   stc
        ret

skip_space:
        cmp byte [si], ' '
        je .skip
        cmp byte [si], 9
        jne .done
.skip:  inc si
        jmp skip_space
.done:  ret

hex_word:
        mov cx, 4
.next:  rol ax, 4
        mov dl, al
        and dl, 0Fh
        add dl, '0'
        cmp dl, '9'
        jbe .store
        add dl, 'A'-'9'-1
.store: mov [di], dl
        inc di
        loop .next
        ret

mux         db 0
started     dd 0
last        dd 0
status      dw 0
retries     dw 0
line        db 'status='
status_hex  db '0000'
            db ' retries='
retries_hex db '0000', 13, 10
line_end:
req         dw RDCU_FN_AUD_MIDI, 0
            dd 0, 0, 0, 300, 0
            dw message, 0
            dd 0
message     times MAX_BYTES db 0
