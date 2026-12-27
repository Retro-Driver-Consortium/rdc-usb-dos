; SERTEST.COM - guest INT 14h readings (record 0016, sections 13.8 and 13.9).
bits 16
cpu 386
org 100h

        cld
        mov si, 81h
        call spaces
        lodsb
        and al, 0DFh
        cmp al, 'W'
        je wait_ticks
        cmp al, 'E'
        je nonempty
        cmp al, 'V'
        je vector
        cmp al, 'O'
        je .mode
        cmp al, 'B'
        je .mode
        cmp al, 'F'
        je .mode
        cmp al, 'S'
        je .mode
        cmp al, 'I'
        je .mode
        cmp al, 'T'
        je .mode
        cmp al, 'N'
        je .mode
        cmp al, 'C'
        jne usage
.mode:  mov [mode], al
        call spaces
        lodsb
        sub al, '0'
        cmp al, 7
        ja usage
        mov [port], al

        cmp byte [mode], 'O'
        je owned

        ; Record 0047, section 6: make and observe a known FOSSIL line.
        cmp byte [mode], 'I'
        je view_init
        cmp byte [mode], 'T'
        je view_status
        cmp byte [mode], 'N'
        je view_info
        cmp byte [mode], 'C'
        je view_cancel
        cmp byte [mode], 'B'
        jne .fossil
        call spaces
        cmp byte [si], '2'
        jne .line
        mov word [line], tx2
        jmp .line
.fossil:
        mov ax, 0400h
        call int14
        cmp ax, 1954h
        jne failed
        mov byte [fossil], 1
.line:  mov ax, 00E3h             ; 9600, 8 data bits, no parity, one stop
        call int14
        jc timed_out
        test ah, 80h
        jnz timed_out
exchange:
        call deadline
        mov si, [line]
.send:  mov al, [si]
        cmp byte [fossil], 0
        jne .nonblocking
        mov ah, 01h
        call int14
        jc timed_out
        test ah, 80h
        jnz timed_out
        jmp .sent
.nonblocking:
        mov ah, 0Bh
        call int14
        cmp ax, 1
        je .sent
        call expired
        jb .send
        jmp timed_out
.sent:  inc si
        inc byte [sent]
        cmp byte [sent], tx_end - tx
        jb .send

        cmp byte [mode], 'S'
        jne .receive_start
.drain: mov ah, 03h
        call int14
        test ah, 40h
        jnz .receive_start
        call expired
        jb .drain
        jmp timed_out

.receive_start:
        call deadline
        mov di, rx
.receive:
        call expired
        jae timed_out
        cmp byte [fossil], 0
        je .bios_ready
        mov ah, 0Ch
        call int14
        cmp ax, 0FFFFh
        je .receive
        jmp .read
.bios_ready:
        mov ah, 03h
        call int14
        jc timed_out
        test ah, 01h
        jz .receive
.read:  mov ah, 02h
        call int14
        jc .receive
        test ah, 80h
        jnz .receive
        stosb
        inc byte [received]
        cmp al, 10
        je received_line
        cmp di, rx_end
        jb .receive
        jmp failed
received_line:
        cmp byte [mode], 'S'
        jne report
        cmp word [line], tx
        jne report
        call print_report
        mov byte [sent], 0
        mov byte [received], 0
        mov word [line], tx2
        mov ax, 5301h                   ; connect the real-mode APM interface
        xor bx, bx
        int 15h
        mov ax, 5307h                   ; suspend all devices, record 0016 section 13.9
        mov bx, 0001h
        mov cx, 0002h
        int 15h
        setc byte [carry]
        mov [status], ah
        jc failed
        mov dword [limit], 364          ; about twenty seconds
        call deadline
.back:  mov ah, 03h
        call int14
        test al, 10h                    ; CTS
        jnz .ready
        call expired
        jb .back
        jmp timed_out
.ready: mov dword [limit], 182
        jmp exchange

timed_out:
        mov word [outcome], timeout
        jmp report
failed:
        mov word [outcome], error
report:
        call print_report
        cmp byte [fossil], 0
        je quit
        mov ah, 05h
        call int14
        jmp quit

print_report:
        mov dx, tx_label
        call string
        mov si, [line]
        mov cl, [sent]
        call hex_bytes
        mov dx, rx_label
        call string
        mov si, rx
        mov cl, [received]
        call hex_bytes
        mov dx, [outcome]
        call string
        mov al, [status]
        call hex_byte
        mov dx, cf_label
        call string
        mov dl, [carry]
        add dl, '0'
        call char
        mov dx, newline
        jmp string

view_init:
        mov ax, 0400h
        call int14
        cmp ax, 1954h
        jne view_fail
        mov ax, 00E3h             ; FOSSIL 9600 8N1
        jmp view_line
view_cancel:
        mov ax, 00C3h             ; FOSSIL 4800 8N1
view_line:
        call int14
        jc view_fail
        test ah, 80h
        jnz view_fail
        jmp view_report
view_status:
        ; Let the worker send the queued line settings before cancellation.
        mov dword [limit], 18
        call deadline
.settle:
        int 28h
        call expired
        jb .settle
        mov dword [limit], 182
        call deadline
.poll:  mov ax, 0300h
        call int14
        mov bx, ax
        and bx, 6010h            ; both transmitter-ready bits and CTS
        cmp bx, 6010h
        je view_report
        push ax
        call expired
        pop ax
        jb .poll
        jmp view_report
view_info:
        push ds
        pop es
        mov di, view_buffer
        mov cx, 19
        mov ax, 1B00h
        call int14
        cmp ax, 19
        jne view_fail
        mov dx, info_label
        call string
        mov al, [view_buffer+18]
        call hex_byte
        jmp end_line
view_report:
        push ax
        mov dx, ax_label
        call string
        pop ax
        call hex_word
        mov dx, cf_label
        call string
        mov dl, [carry]
        add dl, '0'
        call char
        jmp end_line
view_fail:
        mov ax, 4C01h
        int 21h

; E checks a redirected report after COMMAND.COM has closed it.
nonempty:
        call spaces
        mov dx, si
.end:   lodsb
        cmp al, 13
        jne .end
        mov byte [si-1], 0
        mov ax, 3D00h
        int 21h
        jc view_fail
        mov bx, ax
        xor cx, cx
        xor dx, dx
        mov ax, 4202h
        int 21h
        jc .failed
        or ax, dx
        jz .failed
        mov ah, 3Eh
        int 21h
        jnc quit
        jmp view_fail
.failed:
        mov ah, 3Eh
        int 21h
        jmp view_fail

; Record 0016 section 14.4 calls on a Windows-owned numbered port.
owned:
        mov ax, 40h
        mov es, ax
.next:
        mov eax, [es:6Ch]
        mov [started], eax
        mov ax, [request]
        mov bx, 0A55Ah
        mov cx, 05AA5h
        movzx dx, byte [port]
        push word [request_flags]
        popf
        pushf
        pop word [input_flags]
        int 14h
        pushf
        pop word [reply+8]
        ; Keep reporting even if the handler changed IF or DF.
        sti
        cld
        mov [reply], ax
        mov [reply+2], bx
        mov [reply+4], cx
        mov [reply+6], dx
        mov eax, [es:6Ch]
        sub eax, [started]
        jnc .elapsed
        add eax, 1800B0h
.elapsed:
        cmp eax, 0FFFFh
        jbe .save_ticks
        mov ax, 0FFFFh
.save_ticks:
        mov [reply+10], ax
        mov dx, call_label
        call string
        mov ax, [request]
        call hex_word
        mov si, input_flags
        mov cx, 7
.print:
        mov dl, ' '
        call char
        lodsw
        call hex_word
        loop .print
        mov dx, newline
        call string
        xor word [request_flags], 1
        test word [request_flags], 1
        jz .next                 ; repeat this call with CF clear
        add word [request], 0100h
        mov byte [request], 05Ah
        cmp byte [request+1], 5
        jb .next
        jmp quit

wait_ticks:
        call spaces
        mov al, [si]
        sub al, '0'
        cmp al, 9
        ja usage
        xor ebx, ebx
.digit: movzx eax, al
        imul ebx, ebx, 10
        add ebx, eax
        cmp ebx, 65535
        ja usage
        inc si
        mov al, [si]
        sub al, '0'
        cmp al, 9
        jbe .digit
        call spaces
        cmp byte [si], 13
        jne usage

        mov ax, 40h
        mov es, ax
        sti
        mov edx, [es:6Ch]
        mov [started], edx
        in al, 61h
        and al, 10h
        mov cl, al
        ; AT refresh toggles port 61h bit 4 about every 15 us.
        mov edi, 200000
.wait:  mov eax, [es:6Ch]
        cmp eax, edx
        je .check
        mov edx, eax
        mov edi, 200000
.check:
        sub eax, [started]
        jnc .same_day
        add eax, 1800B0h
.same_day:
        cmp eax, ebx
        jae .done
        in al, 80h               ; I/O delay between refresh samples
        in al, 61h
        and al, 10h
        cmp al, cl
        je .wait
        mov cl, al
        dec edi
        jnz .wait
        cmp edx, [es:6Ch]
        jne .wait
        jmp view_fail
.done:  mov dx, wait_done
        call string
        jmp end_line

vector:
        mov ax, 3514h
        int 21h
        push bx
        push es
        mov dx, vec_label
        call string
        pop ax
        call hex_word
        mov dl, ':'
        call char
        pop ax
        call hex_word
end_line:
        mov dx, newline
        call string
quit:   mov ax, 4C00h
        int 21h
usage:
        mov dx, help
        call string
        mov ax, 4C02h
        int 21h

spaces:
        cmp byte [si], ' '
        jne .done
        inc si
        jmp spaces
.done:  ret

int14:
        push si
        push di
        movzx dx, byte [port]
        clc                     ; some BIOS handlers preserve the caller's carry
        int 14h
        setc byte [carry]
        mov [status], ah
        pop di
        pop si
        ret

ticks:
        xor ah, ah
        int 1Ah
        movzx eax, cx
        shl eax, 16
        mov ax, dx
        ret
deadline:
        call ticks
        mov [started], eax
        ret
expired:
        call ticks
        sub eax, [started]
        jnc .same_day
        add eax, 1800B0h
.same_day:
        cmp eax, [limit]
        ret

hex_bytes:
        movzx cx, cl
        jcxz .done
.next:  lodsb
        call hex_byte
        loop .next
.done:  ret
hex_word:
        xchg al, ah
        call hex_byte
        xchg al, ah
hex_byte:
        push ax
        shr al, 4
        call nibble
        pop ax
        push ax
        and al, 0Fh
        call nibble
        pop ax
        ret
nibble:
        movzx bx, al
        mov dl, [digits+bx]
char:
        push ax
        push cx
        mov ah, 02h
        int 21h
        pop cx
        pop ax
        ret
string:
        mov ah, 09h
        int 21h
        ret

digits  db '0123456789ABCDEF'
tx      db 'RDCU TX', 10
tx_end:
tx2     db 'RDCU T2', 10
tx_label db 'TX $'
rx_label db 13, 10, 'RX $'
ok      db 13, 10, 'OK AH=$'
timeout db 13, 10, 'TIMEOUT AH=$'
error   db 13, 10, 'ERROR AH=$'
cf_label db ' CF=$'
vec_label db 'INT14 $'
newline db 13, 10, '$'
ax_label db 'AX $'
info_label db 'INFO $'
view_buffer times 19 db 0
wait_done db 'WAIT DONE$'
call_label db 'INT14 $'
request dw 00E3h
request_flags dw 0203h           ; IF set, alternate CF for every request
input_flags dw 0
reply times 6 dw 0
help    db 'SERTEST B n [2] / F n / S n / V / I n / T n / N n / C n / O n / W n / E file', 13, 10, '$'
outcome dw ok
line    dw tx
limit   dd 182                          ; about ten seconds at 18.2 ticks per second
started dd 0
port    db 0
mode    db 0
fossil  db 0
sent    db 0
received db 0
status  db 0
carry   db 0
rx      times 80 db 0
rx_end:
