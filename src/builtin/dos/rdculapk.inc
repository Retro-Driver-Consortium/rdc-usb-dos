; rdculapk.inc - RDCULAP.SYS: the keyboard controller's resident part (design record 0058,
; sections 6 and 9): the transaction, the watch, the stand-down and an owed AEh. The calls
; are in README.md beside this file. NASM, bits 16, included before the resident end; the
; includer has rdculapt.inc (clk_begin, clk_step). Written new in rdc-usb-dos.
;
; One rule above all: whatever fails, the PC's own keyboard types on. No keyboard byte is
; read here; port 60h is read only where the status says the byte is the pad's, or for the
; command byte with the keyboard held off.

KB_STOOD        equ 01h         ; stood down until the next start
KB_TRIP         equ 02h         ; the watch turned the port off; on again after a second
KB_PASS         equ 04h         ; stood down and drained: the BIOS's handlers are passed to
KB_CLOSED       equ 08h         ; given back to the BIOS by kbk_close
KB_SHUT         equ 10h         ; ... with the port left off

KBF_START       equ 01h         ; between kbi_start and kbi_end
KBF_FOUND       equ 02h         ; kb_found is valid
KBF_CLIENT      equ 04h         ; a BIOS client has enabled its pointing device: the port is its
KBF_TOUCHED     equ 08h         ; kbk_open has begun on the controller: before, none of it is ours
KBF_SAID        equ 10h         ; the line about a controller that does not answer is printed
KBF_KEYS        equ 20h         ; keys of an I2C keyboard are written (rdculapy.inc)

KB_200US        equ 239         ; input clocks of the timer chip
KB_2MS          equ 2386
KB_20MS         equ 23860
KB_50MS         equ 59660
KB_10S          equ 11931820
KB_TRIES        equ 250         ; keyboard bytes a transaction lets IRQ 1 take first
KB_DEADLINE     equ 9           ; ticks a byte of the pad may stay (half a second)
KB_BACK         equ 19          ; ticks the port stays off after a trip
KB_MINUTE       equ 1092
KB_BUDGET       equ 182         ; ticks of a start (10 s)

; The block the core reads and writes (rdculapk.h)
kbk_shared:
kb_ccb          db 0            ; the command byte, both disable bits clear
kb_state        db 0
kb_spent        db 0            ; the start's budget is spent
kb_taken_n      db 0            ; bytes of the pad read: the watch's progress
kb_silent       db 0            ; the core left the pad reset and silent
kb_wrote        db 0            ; the core has written to the controller since kbw_leave

kb_seen         db 0
kb_left         db 0            ; ticks left of the deadline; 0: none runs
kb_idle         db 0            ; ticks in a row with no reader at work
kb_mark         db 0
kb_back         db 0
kb_latch        db 0            ; a byte was read here and not by the IRQ 12 handler
kb_ae           db 0            ; AEh: 1 owed, 2 written and not yet taken (kb_owe)
kb_a7           db 0            ; A7h, the same
kb_flags        db 0
kb_found        db 0            ; as found: the aux interrupt bit (02h), IRQ 12's mask (10h)
kb_byte         db 0            ; the command byte as read
kb_want         db 0
kb_age1         dw 0FFFFh       ; ticks since the last trip and since the one before
kb_age2         dw 0FFFFh
kb_ticks        dw 0
kb_ask          db 0            ; kb_guest is asking

; CF set if the input buffer is still full after CX input clocks. Changes AL.
kb_ibf: push bx
        push edx
        call clk_begin
.poll:  in al, 64h
        test al, 02h
        jz .done                ; TEST leaves CF clear
        call clk_step
        cmp dx, cx
        jb .poll
        stc
.done:  pop edx
        pop bx
        ret

; The one owner of "the keyboard interface may be off" is kb_ae, and this makes the debt. A
; controller that has not taken a byte in its time may have cost anyone's AEh, the BIOS's
; too: its handler sends ADh, waits for the input buffer and gives up. So an AEh is owed,
; whoever sent the ADh. An A7h not yet taken may have been written over: owed again. Paid by
; every tick, every return from the core, every end of a transaction, a start's end and INT
; 19h, at the first of them that finds the input buffer free; never dropped. A status of
; FFh is no controller. Changes AL.
kb_owe: in al, 64h
        cmp al, 0FFh
        je .done
        mov byte [cs:kb_ae], 1
        cmp byte [cs:kb_a7], 2
        jne .done
        mov byte [cs:kb_a7], 1
.done:  ret

; After the BIOS's INT 09h: what it left for the controller is taken in 0.2 ms, or AEh is
; owed. Every register and the flags are kept.
kbw_key:
        pushf
        cmp byte [cs:kb_flags], 0
        je .done
        push ax
        push cx
        mov cx, KB_200US
        call kb_ibf
        jnc .taken
        call kb_owe
.taken: pop cx
        pop ax
.done:  popf
        ret

; CX input clocks pass. Changes AL.
kb_delay:
        push bx
        push edx
        call clk_begin
.poll:  in al, 80h
        call clk_step
        cmp dx, cx
        jb .poll
        pop edx
        pop bx
        ret

; One pass at an owed command: SI its variable, AH the command. Written where the input
; buffer is free, done with once the controller has taken it. Changes AL, CX.
kb_step:
        cmp byte [cs:si], 0
        je .done
        in al, 64h
        test al, 02h
        jnz .done
        cmp byte [cs:si], 2
        je .taken
        mov al, ah
        out 64h, al
        mov byte [cs:si], 2
        mov cx, KB_2MS
        call kb_ibf
        jc .done
.taken: mov byte [cs:si], 0
.done:  ret

; AEh now: the keyboard on, a command waiting for its data byte cancelled. A controller
; still busy after 20 ms is owed it: kbw_tick sends it. Changes AX, CX, SI.
kb_ae_now:
        mov byte [cs:kb_ae], 1
        mov cx, KB_20MS
        call kb_ibf
        mov si, kb_ae
        mov ah, 0AEh
        jmp kb_step

kb_a7_now:
        mov byte [cs:kb_a7], 1
        mov si, kb_a7
        mov ah, 0A7h
        jmp kb_step

; A byte of the pad in the output buffer is read and dropped. Changes AL.
kb_drop:
        in al, 64h
        and al, 21h
        cmp al, 21h
        jne .done
        in al, 60h
        inc byte [cs:kb_taken_n]
        or byte [cs:kb_latch], 1        ; its IRQ 12 may still be asked for (cp_tick)
.done:  ret

; Stood down and drained: from here the BIOS's handlers are passed to. Changes AL.
kb_drained:
        test byte [cs:kb_state], KB_STOOD
        jz .done
        cmp byte [cs:kb_a7], 0
        jne .done
        in al, 64h
        and al, 21h
        cmp al, 21h
        je .done
        or byte [cs:kb_state], KB_PASS
.done:  ret

; The watch turns the port off (record 0058, section 9). IF clear. Changes AX, CX, SI.
kb_trip:
        mov byte [cs:kb_left], 0
        mov byte [cs:kb_idle], 0
        call kb_a7_now
        call kb_drop
        test byte [cs:kb_state], KB_STOOD
        jnz .done
        cmp word [cs:kb_age2], KB_MINUTE
        jb kb_down              ; the third time within a minute
        mov ax, [cs:kb_age1]
        mov [cs:kb_age2], ax
        mov word [cs:kb_age1], 0
        or byte [cs:kb_state], KB_TRIP
        mov byte [cs:kb_back], KB_BACK
.done:  ret

; Section 6's steps 1 and 2: nothing of ours turns the port on again, it is turned off and
; the byte left is read. IF clear. Changes AX, CX, SI.
kb_down:
        and byte [cs:kb_state], ~KB_TRIP
        or byte [cs:kb_state], KB_STOOD
        call kb_a7_now
        call kb_drop
        jmp kb_drained

;
; CF=1: Windows runs in 386 enhanced mode, and this code in one of its virtual machines.
; The controller seen there is the one Windows' keyboard driver makes up: a byte that waits
; is that machine's, an A7h written is thrown away and an AEh is not sent (design record
; 0060, section 1). Asked only where the port has been given back or stood down, since
; Windows is given it back first; a tick that comes while it is asked takes the answer for
; yes. Every register is kept.
kb_guest:
        test byte [cs:kb_state], KB_CLOSED | KB_STOOD
        jz .no
        cmp byte [cs:kb_ask], 0
        jne .yes
        mov byte [cs:kb_ask], 1
        push eax
        push ebx
        push ecx
        push edx
        push esi
        push edi
        push ebp
        push ds
        push es
        mov ax, 1600h
        int 2Fh
        cli
        test al, 7Fh                    ; 0 or 80h: not in enhanced mode
        pop es
        pop ds
        pop ebp
        pop edi
        pop esi
        pop edx
        pop ecx
        pop ebx
        pop eax
        mov byte [cs:kb_ask], 0         ; the flags are still TEST's
        jz .no
.yes:   stc
        ret
.no:    clc
        ret

kbk_standdown:
        pushf
        cli
        push ax
        push cx
        push si
        call kb_down
        pop si
        pop cx
        pop ax
        popf
        ret

; INT 08h, at every tick, before every guard of the hook.
kbw_tick:
        pushf
        cli
        push ax
        push cx
        push si
        test byte [cs:kb_flags], KBF_START
        jz .ages
        inc word [cs:kb_ticks]
        cmp word [cs:kb_ticks], KB_BUDGET
        jb .ages
        mov byte [cs:kb_spent], 1
.ages:  inc word [cs:kb_age1]
        jnz .age2
        dec word [cs:kb_age1]
.age2:  inc word [cs:kb_age2]
        jnz .owed
        dec word [cs:kb_age2]
.owed:  cmp byte [cs:kb_flags], 0
        je .done
        mov cx, KB_2MS                  ; a program's own byte, just written, is not one lost
        call kb_ibf
        jnc .pay
        call kb_owe
.pay:   mov al, [cs:kb_ae]
        or al, [cs:kb_a7]
        jz .free
        call kb_guest                   ; a debt is kept while Windows has the controller
        jc .done
.free:  mov si, kb_ae
        mov ah, 0AEh
        call kb_step
        test byte [cs:kb_flags], KBF_TOUCHED
        jz .done
        mov al, [cs:kb_a7]
        mov ah, 0A7h
        mov si, kb_a7
        push ax
        call kb_step
        pop ax
        test al, al
        jz .kept
        cmp byte [cs:kb_a7], 0
        jne .kept
        call kb_drop                    ; a byte sent before the port went off
.kept:
        test byte [cs:kb_state], KB_TRIP
        jz .drain
        cmp byte [cs:kb_a7], 0
        jne .drain
        dec byte [cs:kb_back]
        jnz .drain
        in al, 64h
        test al, 02h
        jz .on
        inc byte [cs:kb_back]
        jmp short .drain
.on:    mov al, 0A8h
        out 64h, al
        and byte [cs:kb_state], ~KB_TRIP
.drain: test byte [cs:kb_state], KB_PASS
        jnz .watch
        call kb_drained
.watch: in al, 64h
        and al, 21h
        cmp al, 21h
        jne .none
        mov al, [cs:kb_taken_n]
        cmp byte [cs:kb_left], 0
        je .first
        cmp al, [cs:kb_seen]
        je .same
.first: mov [cs:kb_seen], al            ; a new byte: its deadline starts
        mov byte [cs:kb_left], KB_DEADLINE
        mov byte [cs:kb_idle], 0
        jmp short .who
.same:  dec byte [cs:kb_left]
        jz .act
.who:   ; a reader that cannot be counted or seen (the BIOS's): the deadline alone
        test byte [cs:kb_state], KB_PASS | KB_CLOSED
        jnz .done
        cmp byte [cs:kb_mark], 0
        jne .busy
        mov al, 0Bh                     ; the slave's in-service register
        out 0A0h, al
        in al, 0A0h
        mov ah, al
        mov al, 0Ah
        out 0A0h, al
        test ah, 10h
        jnz .busy
        in al, 0A0h                     ; IRQ 12 asked for and open in both masks: its
        test al, 10h                    ; handler has not had its turn. A virtual machine
        jz .idle                        ; held up gives the ticks it missed one after another
        in al, 0A1h
        test al, 10h
        jnz .idle
        in al, 21h
        test al, 04h
        jz .busy
.idle:  inc byte [cs:kb_idle]
        cmp byte [cs:kb_idle], 2        ; nobody at two ticks
        jb .done
.act:   call kb_guest
        jc .none
        call kb_trip
        jmp short .done
.busy:  mov byte [cs:kb_idle], 0
        jmp short .done
.none:  mov byte [cs:kb_left], 0
        mov byte [cs:kb_idle], 0
.done:  pop si
        pop cx
        pop ax
        popf
        ret

; The head of the IRQ 12 handler. CF=1: ended here, return. CF=0, ZF=0: the loader's
; reader. CF=0, ZF=1: chain to the handler it replaced (the BIOS's). An IRQ 12 with no byte
; of the pad in the buffer is ended here in every state: the BIOS's handler would read port
; 60h whatever is there, and take a key.
kbw_irq12:
        push ax
        test byte [cs:kb_flags], KBF_TOUCHED
        jz .mine
        in al, 64h
        and al, 21h
        cmp al, 21h
        jne .end
        inc byte [cs:kb_taken_n]        ; every byte that raises IRQ 12, whoever reads it
        test byte [cs:kb_state], KB_STOOD | KB_CLOSED
        jz .mine
        test byte [cs:kb_state], KB_PASS | KB_CLOSED
        jz .drop
        pop ax
        cmp ax, ax
        ret
.drop:  in al, 60h
.end:   mov al, 20h
        out 0A0h, al
        out 20h, al
        pop ax
        stc
        ret
.mine:  pop ax
        test sp, sp             ; ZF=0, CF=0
        ret

; INT 15h C2h, AX and BX the caller's: CF=1: pass the call to what was replaced. A client
; that has enabled its pointing device (C200h, BH=1) keeps the port: a disable is not taken
; back, its result not being known here.
kbw_pass:
        test byte [cs:kb_state], KB_PASS | KB_CLOSED
        jz .no
        cmp ax, 0C200h
        jne .yes
        cmp bh, 1
        jne .yes
        or byte [cs:kb_flags], KBF_CLIENT
.yes:   stc
.no:    ret                     ; TEST left CF clear

kbw_taken:
        pushf
        inc byte [cs:kb_taken_n]
        popf
        ret

kbw_enter:
        pushf
        inc byte [cs:kb_mark]
        popf
        ret

; After every call into the core, with interrupts off since before the call returned: where
; the core has written to the controller, AEh, whatever it left (ADh, a D4h without its
; byte), and the port off again where it has to stay off. Where it has not, nothing is sent:
; a program may hold the keyboard off on purpose.
kbw_leave:
        pushf
        cli
        push ax
        push cx
        push si
        cmp byte [cs:kb_mark], 0
        je .outer
        dec byte [cs:kb_mark]
        jnz .done
.outer: test byte [cs:kb_flags], KBF_TOUCHED
        jz .done
        cmp byte [cs:kb_wrote], 0
        je .done
        mov byte [cs:kb_wrote], 0
        call kb_ae_now
        test byte [cs:kb_state], KB_TRIP
        jnz .off
        test byte [cs:kb_flags], KBF_CLIENT
        jnz .done
        test byte [cs:kb_state], KB_STOOD | KB_SHUT
        jz .done
.off:   call kb_a7_now
.done:  pop si
        pop cx
        pop ax
        popf
        ret

; One pass of a queue drain: AH = D2h, D3h or D4h, AL = the data byte, with interrupts off
; and both buffers empty. CF=1: not written, the entry stays queued. A D3h or D4h is dropped
; (CF=0) while the port is not ours to turn on.
kbk_write:
        pushf
        push ax
        push bx
        push cx
        push si
        mov bx, ax
        cmp bh, 0D2h
        je .go
        test byte [cs:kb_state], KB_STOOD | KB_TRIP | KB_CLOSED
        jnz .ok
.go:    in al, 64h                      ; a key that came since the caller looked
        test al, 03h
        jnz .busy
        mov al, bh
        out 64h, al
        mov cx, KB_2MS
        call kb_ibf
        jc .cut
        mov al, bl
        out 60h, al
.ok:    pop si
        pop cx
        pop bx
        pop ax
        popf
        clc
        ret
.cut:   call kb_ae_now          ; before anyone else's byte could be taken as its data
.busy:
        pop si
        pop cx
        pop bx
        pop ax
        popf
        stc
        ret

; The transaction of section 6. IF clear on entry, and on return; interrupts are let in
; between its steps, never with the keyboard held off. kb_want: the aux interrupt bit to
; set (02h or 0), or 0FFh to leave it. CF=1: the command byte was not read (nothing of it
; changed), or its write was cut short. CF=0: AL = the command byte as it now stands.
; IRQ 12 is left masked. Changes AX, CX, SI.
kb_txn: push bx
        test byte [cs:kb_flags], KBF_TOUCHED
        jnz .mask
        in al, 0A1h
        and al, 10h
        mov [cs:kb_found], al           ; IRQ 12's mask as found
        or byte [cs:kb_flags], KBF_TOUCHED
.mask:  in al, 0A1h
        or al, 10h
        out 0A1h, al
        mov cx, KB_20MS
        call kb_ibf
        jc .busy                        ; it takes no command
        call kb_a7_now
        cmp byte [cs:kb_a7], 0
        jne .busy
        mov bl, KB_TRIES
.again: dec bl
        jz .fail
        cmp byte [cs:kb_spent], 0       ; the start's budget
        jne .fail
        sti
        nop
        cli
        in al, 64h
        test al, 01h
        jz .empty
        test al, 20h
        jnz .aux
        sti                             ; a keyboard byte: IRQ 1 takes it
        push bx
        push edx
        call clk_begin
.held:  in al, 64h
        test al, 01h
        jz .gone
        call clk_step
        cmp dx, KB_2MS
        jb .held
.gone:  pop edx
        pop bx
        cli
        jmp short .again
.aux:   in al, 60h
        jmp short .again
.empty: mov cx, KB_20MS               ; the BIOS may have written in between
        call kb_ibf
        jc .fail
        mov al, 0ADh
        out 64h, al
        mov cx, KB_20MS
        call kb_ibf
        jc .fail
        mov cx, KB_2MS                  ; a byte already on the wire
        call kb_delay
        in al, 64h
        test al, 01h
        jnz .again
        mov al, 20h
        out 64h, al
        mov bl, 2                       ; up to 100 ms for 20h to be taken and answered
        push edx
.wait:  push bx
        call clk_begin
.reply: in al, 64h
        test al, 01h
        jz .not
        test al, 20h
        jz .got
        in al, 60h
.not:   call clk_step
        cmp dx, KB_50MS
        jb .reply
        pop bx
        dec bl
        jnz .wait
        pop edx
        jmp short .fail
.got:   pop bx
        pop edx
        in al, 60h
        mov [cs:kb_byte], al
        and al, 0C9h                    ; the keyboard's interrupt and translation set, the
        cmp al, 41h                     ; reserved bits clear: else not the command byte, or
        mov al, [cs:kb_byte]            ; not a PC's, and nothing of it is written
        jne .fail
        cmp byte [cs:kb_want], 0FFh
        je .keep
        mov ah, al
        and al, 0FDh
        or al, [cs:kb_want]
        cmp al, ah
        je .keep
        and al, 0EFh                    ; the keyboard on; the aux port stays off
        or al, 20h
        mov ah, al
        mov al, 60h
        out 64h, al
        mov cx, KB_2MS
        call kb_ibf
        jc .fail
        mov al, ah
        out 60h, al
        mov cx, KB_20MS
        call kb_ibf
.keep:  call kb_ae_now
        mov al, [cs:kb_byte]
        cmp byte [cs:kb_want], 0FFh
        je .ok
        and al, 0FDh
        or al, [cs:kb_want]
.ok:    pop bx
        clc
        ret
.busy:  call kb_owe
        jmp short .none
.fail:  call kb_ae_now                  ; every way out
.none:  pop bx
        stc
        ret

; The start, and before the core takes the pad again: BL = 1 to set the aux interrupt bit.
; CF=1: nothing taken. CF=0: AL = the command byte, IRQ 12 masked, the port off.
kbk_open:
        pushf
        cli
        push cx
        push si
        push bx
        test byte [cs:kb_state], KB_STOOD
        jnz .fail
        cmp byte [cs:kb_spent], 0       ; a start's budget
        jne .fail
        and byte [cs:kb_state], ~(KB_TRIP | KB_CLOSED | KB_SHUT)
        and byte [cs:kb_flags], ~KBF_CLIENT
        mov byte [cs:kb_silent], 0
        mov byte [cs:kb_left], 0
        mov byte [cs:kb_want], 0FFh
        cmp bl, 1
        jne .txn
        mov byte [cs:kb_want], 02h
.txn:   call kb_txn
        jc .fail
        mov ah, al
        test byte [cs:kb_flags], KBF_FOUND
        jnz .kept
        mov al, [cs:kb_byte]
        and al, 02h
        or [cs:kb_found], al
        or byte [cs:kb_flags], KBF_FOUND
.kept:  mov al, ah
        and al, 0CFh
        mov [cs:kb_ccb], al
        pop bx
        pop si
        pop cx
        popf
        clc
        ret
.fail:  pop bx
        pop si
        pop cx
        popf
        stc
        ret

; A start that fails, and 1605h. CL = 1, or kbk_pad_silent called since kbk_open: the port is
; left on (the pad has answered its reset and is silent). The aux interrupt bit and IRQ 12's mask as found, AEh.
kbk_close:
        pushf
        cli
        push ax
        push cx
        push si
        test byte [cs:kb_flags], KBF_TOUCHED
        jz .done                        ; never begun: the port may be another's
        or cl, [cs:kb_silent]
        push cx
        test byte [cs:kb_flags], KBF_FOUND
        jz .state                       ; never opened: nothing was changed
        mov al, [cs:kb_found]
        and al, 02h
        mov [cs:kb_want], al
        call kb_txn
        jnc .state
        call kb_txn                     ; once more: the aux interrupt bit is owed
.state: pop cx
        test byte [cs:kb_state], KB_STOOD
        jnz .shut
        and byte [cs:kb_state], ~KB_TRIP
        or byte [cs:kb_state], KB_CLOSED
        cmp cl, 1
        jne .shut
        mov cx, KB_20MS
        call kb_ibf
        jc .busy
        mov al, 0A8h
        out 64h, al
        jmp short .mask
.busy:  call kb_owe
.shut:  or byte [cs:kb_state], KB_SHUT
        call kb_a7_now
.mask:  in al, 0A1h
        and al, 0EFh
        mov ah, [cs:kb_found]
        and ah, 10h
        or al, ah
        out 0A1h, al
.done:  pop si
        pop cx
        pop ax
        popf
        ret
