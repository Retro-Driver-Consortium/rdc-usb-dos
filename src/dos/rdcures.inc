; rdcures.inc - RDCUDOS.SYS, the first milestone: the shell's own resident part.
;
; Written new in rdc-usb-dos (design record 0002, section 4.1, and section 4.4 for
; st_irq0 and polls_on); not from WINUSB. Included by rdcudos.asm at the end of its
; resident data, before resident_end.
;
; What it holds:
;   have_tsc       whether the processor has a time stamp counter (INIT sets it)
;   polls_on       set when INIT ends: until then int08 counts IRQ0s and chains, and
;                  does not poll (it is hooked before the init entry, section 4.4)
;   st_block       the shell's statistics of its calls into RDCUCORE.BIN, which
;                  the image reads by the linear address it is given at init
;                  (rdcutest.h, struct rdcu_shell: the same layout)
;   rdcu_timed     callcore with the counter read before and after: the length
;                  of every call, the longest of each entry logged when it grows
;   rdcu_e9msg ... the shell's own lines to port E9h, where the readings of this
;                  milestone capture them; port E9h is QEMU's debug console and
;                  goes nowhere on most machines
; And, of the fourth milestone (section 4.5):
;   cb             the block layer's control block: the units, their BPBs and
;                  labels, which DOS reads by far pointer, the BIOS disks'
;                  geometry and the drives DOS made of them; the image reads and
;                  writes it by its linear address (rdcublk.h, struct wincb: the
;                  same layout, the CB_ equates below)
;   req_dos,       the request blocks: a device request and an INT 13h transfer,
;   req_i13        each handed to the image and run to its end by rdcu_req_run
;   kq_head ...    the USB keyboard's bytes for the keyboard controller (design
;                  record 0003): the ring the image fills and kq_drain empties
;   rdcu_req_run   the timer entry called back to back, interrupts enabled between
;                  calls, until the worker has served the request
; And, of record 0002, section 4.15:
;   rdcu_apm15     INT 15h function 53h: the controllers stopped before an APM
;                  suspend or standby and started again after it; a resume event
;                  without a stop of this driver's served the same way
; Nothing here but rdcu_req_run waits, and nothing here calls DOS, so all of it may
; run inside an interrupt handler; rdcu_req_run is called only from the device
; request entry and the INT 13h service.

have_tsc        db 0
polls_on        db 0
                align 4
st_block:
st_calls        times RDCU_NENT dd 0    ; +0  calls of each entry, counted at the call's end
st_last         times RDCU_NENT dd 0    ; +16 the last call's length, counter ticks
st_max          times RDCU_NENT dd 0    ; +32 the longest call's length
st_refused      dd 0                    ; +48 calls callcore refused (it returned -1)
st_unsafe       dd 0                    ; +52 timer ticks at which DOS was not safe
st_in13         dd 0                    ; +56 DOS idle calls during a BIOS disk call
st_busy         dd 0                    ; +60 polls refused: busy, or the IRQ stack in use
st_khz          dd 0                    ; +64 counter ticks per ms, from the init entry
st_long1        times RDCU_NENT dd 0    ; +68 calls of 1 ms or longer
st_long5        times RDCU_NENT dd 0    ; +84 calls of 5 ms or longer
st_irq0         dd 0                    ; +100 IRQ0s, counted first in int08: the PIT clock's N
st_fp_calls     dd 0                    ; +104 faster polls made (design record 0004, stage 2)
st_fp_held      dd 0                    ; +108 faster polls not made: the tick's allowance was spent
st_total        dd 0, 0                 ; +112 counter ticks spent in calls into the image, in all
st_fp_total     dd 0, 0                 ; +120 of them, in faster polls
st_fp_on        dd 0                    ; +128 1 when the switch /RTC was given and the RTC's interrupt is on
st_rtc_own      dd 0                    ; +132 RTC interrupts answered here, the BIOS's handler not chained (stage 3)
st_rtc_chain    dd 0                    ; +136 RTC interrupts for which the BIOS's handler was chained
st_poll_from    dd 0                    ; +140 the hook a poll came from, its low byte written by int08 (0),
                                        ; int28 and poll16 (1) and rdcu_fp_poll (2) before do_poll (record 0002, section 4.22)
                                        ; byte 1 permits shared hold recovery for this call only (record 0004, section 16)
st_irqstk       dd 0                    ; +144 irq_ss, with irq_sp after it (rdcudos.asm), linear: the stack do_poll was entered on
st_stacks       dd 0                    ; +148 rq_stack, linear, with irq_stack after it, each 1,024 bytes, filled at INIT (record 0004, section 5.12)
st_mask_text    times 896 db 0         ; +152 rdcutest.h, DOS stop diagnostics
st_rtc_need     dd 0                    ; +1048 the image's: a started controller is polled (record 0004, section 18.4)
st_t0           dd 0                    ; the counter at the current call's start
st_thr1         dd 0                    ; 1 ms and 5 ms in counter ticks, once st_khz is known
st_thr5         dd 0

; rdcu_timed: as callcore (EAX = the entry, EBX = its argument; returns EAX), with
; the call's length measured by the time stamp counter where there is one.
; Interrupts are off from the first reading to the last, so no other call can
; come between them. The gate is asked first (rdcuwin.inc; record 0002, sections
; 4.16 and 4.17): a call it refuses is not made, and -1 is returned. Interrupts
; are off from the gate's question to the image's return, the owed start's call
; included, and the caller's flags put back on every return (design record 0019,
; question 590): no hook, a restart's above all, can come between the gate's
; answer and the call it let through.
%ifndef RDCU_API_V09
%define RDCU_API_V09 0
%endif

rdcu_timed:
        pushf
        cli
        ; A serial caller may have started waiting before the stop began.
        cmp eax, RDCU_E_TIMER
        jne .gate
        cmp ebx, RDCU_TA_SER
        jne .gate
        cmp byte [cs:stop_run], 0
        jne .refused
        test di, di                     ; only a serial wait has a saved generation
        jz .gate
        push dx
        mov dx, [cs:stop_gen]
        cmp dx, [bp+L_STOP_GEN]
        pop dx
        jne .refused
.gate:
%if RDCU_API_V09
        call rdcu_gate
        jc .refused
        cmp byte [cs:v86_owed], 0
        je .go
        ; Only the regular timer on the original host retires ownership.
        ; Other legacy calls continue while generic admission is closed.
        cmp eax, RDCU_E_TIMER
        jne .go
        test ebx, ebx                   ; RDCU_TA_HOOK
        jnz .go
        cmp byte [cs:v86_st], 0
        je .api_stop
        mov eax, [cs:v86_i67]
        cmp eax, [cs:gate_vcpi_vec]
        mov eax, RDCU_E_TIMER
        jne .go
.api_stop:
        push ebx
        mov ebx, RDCU_TA_API_STOP
        call .go2
        pop ebx
        cmp eax, RDCU_TR_STOPPED
        jne .api_resume
        mov byte [cs:v86_owed], 0
.api_resume:
        popf
        ret
%else
        call rdcu_gate
        jnc .go
%endif
.refused:
        popf
        mov eax, -1
        ret
.go:    cmp eax, RDCU_E_TIMER
        jne .owed
        cmp bl, RDCU_TA_IRQ
        je .go1                         ; service the source before any worker call (section 17.1)
.owed:  cmp byte [cs:ho_owed], 0
        je .go1
        mov byte [cs:ho_owed], 0
        push eax
        push ebx
        mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_START
        call .go2
        cmp eax, -1
        jne .gs
        mov byte [cs:ho_owed], 1
.gs:    pop ebx
        pop eax
%if RDCU_API_V09
        cmp al, RDCU_E_TIMER
        jne .go1
        test bl, bl
        jz .returned
        test byte [cs:s14_in], 80h
        jnz .returned
%endif
.go1:   call .go2
.returned:
        popf
        ret
.go2:   cmp byte [cs:have_tsc], 0
        jne .t
        push esi                        ; no counter: the call counted, not timed
        movzx esi, al
        shl si, 2
        call callcore
        inc dword [cs:st_calls+si]
        cmp eax, -1
        jne .n
        inc dword [cs:st_refused]
.n:     pop esi
        ret
.t:     pushf
        cli
        push edx
        push esi
        movzx esi, al
        shl si, 2
        push eax
        rdtsc
        mov [cs:st_t0], eax
        pop eax
        call callcore
        push eax
        rdtsc
        sub eax, [cs:st_t0]
        inc dword [cs:st_calls+si]
        mov [cs:st_last+si], eax
        add [cs:st_total], eax
        adc dword [cs:st_total+4], 0
        cmp dword [cs:st_thr1], 0
        jne .thr
        push eax
        mov eax, [cs:st_khz]
        mov [cs:st_thr1], eax
        imul eax, eax, 5
        mov [cs:st_thr5], eax
        pop eax
.thr:   cmp dword [cs:st_thr1], 0
        je .long
        cmp eax, [cs:st_thr1]
        jb .long
        inc dword [cs:st_long1+si]
        cmp eax, [cs:st_thr5]
        jb .long
        inc dword [cs:st_long5+si]
.long:  cmp eax, [cs:st_max+si]
        jbe .nomax
        mov [cs:st_max+si], eax
        call rdcu_log_max
.nomax: pop eax
        cmp eax, -1
        jne .x
        inc dword [cs:st_refused]
.x:     pop esi
        pop edx
        popf
        ret

; The faster poll (design record 0004, stage 2): the poll int70u makes on every
; fourth interrupt of the RTC, when DOS is safe. It is made only while the polls
; are admitted, and only within an allowance of time for each BIOS tick: once the
; faster polls of this tick have taken FP_MS milliseconds by the time stamp
; counter, no more are made until the tick count at 40:6Ch has moved, and the
; ordinary poll of INT 08h serves. Without a counter the calls cannot be timed
; here, and the allowance is FP_MAXN polls a tick, spaced over the tick: one for
; every fourth call here, so one for every sixteenth interrupt of the RTC (15.6
; ms apart at 1,024 Hz). A poll that do_poll refuses (the image busy, the IRQ
; stack in use) is not counted.
FP_MS           equ 14                  ; a quarter of a tick's 54.9 ms; a draft figure
FP_MAXN         equ 4
                align 4
fp_allow        dd 0
fp_used         dd 0
fp_tick         dw 0
fp_n            db 0
fp_want         db 0                    ; the switch /RTC
fp_div          db 0
rdcu_fp_poll:
        cmp byte [cs:polls_on], 0
        je .x
        push eax
        push ds
        xor ax, ax
        mov ds, ax
        mov ax, [046Ch]
        pop ds
        cmp ax, [cs:fp_tick]
        je .same
        mov [cs:fp_tick], ax
        mov dword [cs:fp_used], 0
        mov byte [cs:fp_n], 0
.same:  cmp byte [cs:have_tsc], 0
        je .count
        mov eax, [cs:fp_allow]
        test eax, eax
        jnz .have
        mov eax, [cs:st_khz]
        imul eax, eax, FP_MS
        mov [cs:fp_allow], eax
.have:  cmp [cs:fp_used], eax
        jae .held
        jmp .go
.count: inc byte [cs:fp_div]
        test byte [cs:fp_div], 3
        jnz .done                       ; not this one: spaced, and not counted as held
        cmp byte [cs:fp_n], FP_MAXN
        jae .held
.go:    mov eax, [cs:st_calls+RDCU_E_TIMER*4]
        mov byte [cs:st_poll_from], 2   ; the RTC's interrupt (record 0002, section 4.22)
        call do_poll
        cmp eax, [cs:st_calls+RDCU_E_TIMER*4]
        je .done                        ; refused
        inc byte [cs:fp_n]
        inc dword [cs:st_fp_calls]
        mov eax, [cs:st_last+RDCU_E_TIMER*4]
        add [cs:fp_used], eax
        add [cs:st_fp_total], eax
        adc dword [cs:st_fp_total+4], 0
        jmp .done
.held:  inc dword [cs:st_fp_held]
.done:  pop eax
.x:     ret

; ---------------------------------------------------------------------------
; The RTC's lifecycle (design record 0004, section 5.10, stage 3). Written new.
;
; What the faster poll takes, it keeps as found and puts back: register A (the
; rate, where usb_rtc_on set one), register B's periodic interrupt enable
; (usb_rtc_off, WINUSB's), line 8's mask, and INT 70h where it is still this
; driver's. Put back when a restart is seen (Ctrl+Alt+Del in the BIOS's keyboard
; intercept, INT 15h function 4Fh, which sees a PS/2 keyboard's keys and the USB
; keyboard's as the driver hands them over; INT 19h) and when Windows starts in
; 386 enhanced mode (INT 2Fh 1605h with DX bit 0 clear), and taken again when it
; ends (1606h). In standard mode the driver keeps it. Nothing here runs without
; the switch /RTC: usb_rtcon gates it.
;
; What is kept is read again each time the driver takes the RTC (rtc_snap: at
; INIT and at Windows' end), so that what is put back and what rdcu_rtc_own
; asks are what the driver last found, not what it found at INIT.
;
; A BIOS wait (INT 15h function 83h or 86h, 40:A0h bit 0) running when the RTC
; is put back needs the periodic interrupt, the rate and lines 8 and 2 as they
; are: then only the faster poll stops, the rest is left, and the BIOS turns the
; periodic interrupt off itself when its wait ends. What was left is the
; driver's own, so the next taking keeps the rate and the two masks as found
; before (rtc_left); and a periodic interrupt found on while a BIOS wait runs is
; the BIOS's, kept as off.
;
; The CMOS index port (70h) cannot be read back, so its value before an access
; here cannot be put back, nor its bit 7 (the NMI mask): every access is made
; with interrupts off, the index written with bit 7 clear, and the index is
; left at 0Dh when the driver is done with it. An NMI handler that writes the
; index between the driver's index write and its data access is not excluded
; (design record 0004, question 12, the limit as stated).
rtc_cond        db 0                    ; /RTC:C: the BIOS's handler chained only while it may have work
rtc_a_found     db 0
rtc_b_found     db 0
rtc_m_found     db 0                    ; bit 0: line 8 was masked as found
rtc_c_found     db 0                    ; bit 2: line 2 (the cascade) was masked as found
rtc_a_set       db 0                    ; usb_rtc_on sets the rate: none was set as found
rtc_let         db 0                    ; Windows has it: 1605h seen, until 1606h
rtc_left        db 0                    ; put back but for a BIOS wait: rate and masks left as the driver set them
rtc_snapw       db 0                    ; rtc_snap found a BIOS wait running
rtc_wait70      db 0                    ; a BIOS wait ran when INT 70h was entered
                align 4
old19           dd 0
old2f           dd 0

rtc_rd: out 70h, al                     ; AL = the register; its value in AL
        jmp short $+2
        in al, 71h
        ret
rtc_wr: out 70h, al                     ; AL = the register, AH = the value
        jmp short $+2
        mov al, ah
        out 71h, al
        ret
rtc_idx:
        push ax
        mov al, 0Dh
        out 70h, al
        pop ax
        ret

; int70u's last act: the index left where the BIOS's handler leaves it
rdcu_rtc_leave:
        cmp byte [cs:usb_rtcon], 0
        je .x
        call rtc_idx
.x:     ret

; int70u's first act. CF set: the interrupt was answered here (register C read,
; the end of interrupt sent to the second PIC and then the first) and the BIOS's
; handler is not chained. CF clear: chain it, as WINUSB does every time, which
; /RTC (and /RTC:A) does. With /RTC:C it is chained whenever it may have work:
; its wait in progress (40:A0h bit 0), an alarm or update interrupt enabled in
; register B, or the periodic interrupt enabled as the driver last found it
; (somebody's before this driver). Otherwise a BIOS that counts its wait down
; at every periodic interrupt would count one nobody asked for.
rdcu_rtc_own:
        push ax                         ; before the BIOS's handler ends a wait: was one
        push ds                         ; running (rdcu_rtc_pie asks)
        mov ax, 40h
        mov ds, ax
        mov al, [00A0h]
        pop ds
        and al, 1
        mov [cs:rtc_wait70], al
        pop ax
        cmp byte [cs:usb_rtcon], 0
        je .chain
        cmp byte [cs:rtc_cond], 0
        je .chain
        test byte [cs:rtc_b_found], 40h
        jnz .chain
        push ax
        push ds
        mov ax, 40h
        mov ds, ax
        test byte [00A0h], 1
        pop ds
        jnz .c1
        mov al, 0Bh
        call rtc_rd
        test al, 30h
        jnz .c1
        mov al, 0Ch
        call rtc_rd
        mov al, 20h
        out 0A0h, al
        out 20h, al
        pop ax
        inc dword [cs:st_rtc_own]
        stc
        ret
.c1:    pop ax
.chain: inc dword [cs:st_rtc_chain]
        clc
        ret

; before usb_rtc_on, with interrupts off: what is there, kept (registers A and
; B, line 8's mask, line 2's mask)
rtc_snap:
        push ax
        push ds
        xor ax, ax
        mov ds, ax
        mov al, [04A0h]
        pop ds
        and al, 1
        mov [cs:rtc_snapw], al
        mov al, 0Bh
        call rtc_rd
        cmp byte [cs:rtc_snapw], 0
        je .b
        and al, 0BFh                    ; on for the BIOS's wait: the BIOS turns it off
.b:     mov [cs:rtc_b_found], al
        cmp byte [cs:rtc_left], 0
        jne .x                          ; the rate and the masks are the driver's: kept as before
        mov al, 0Ah
        call rtc_rd
        mov [cs:rtc_a_found], al
        mov byte [cs:rtc_a_set], 0
        test al, 0Fh
        jnz .rate
        mov byte [cs:rtc_a_set], 1
.rate:  in al, 0A1h
        and al, 1
        mov [cs:rtc_m_found], al
        in al, 21h
        and al, 4
        mov [cs:rtc_c_found], al
.x:     call rtc_idx
        pop ax
        ret

; after usb_rtc_on, which keeps register B as it found it in usb_rtcb for
; usb_rtc_off: a periodic interrupt on there for a BIOS wait is kept as off
rtc_took:
        cmp byte [cs:rtc_snapw], 0
        je .x
        and byte [cs:usb_rtcb], 0BFh
.x:     jmp rtc_idx

; at INIT, before usb_rtc_on: what is there, kept and logged
rdcu_rtc_found:
        pushf
        cli
        push ax
        push si
        call rtc_snap
        mov si, e9_rtc1
        call rtc_log
        pop si
        pop ax
        popf
        ret

; the line "shell: rtc <what at CS:SI>: A=xx B=xx line 8 mask=x INT 70h=ssss:oooo",
; the registers as they read now
rtc_log:
        push ax
        push ds
        push si
        mov si, e9_rtc0
        call e9_str
        pop si
        call e9_str
        mov si, e9_rtcA
        call e9_str
        mov al, 0Ah
        call rtc_rd
        call e9_hex2
        mov si, e9_rtcB
        call e9_str
        mov al, 0Bh
        call rtc_rd
        call e9_hex2
        call rtc_idx
        mov si, e9_rtcM
        call e9_str
        in al, 0A1h
        and al, 1
        add al, '0'
        call e9_chr
        mov si, e9_rtcC
        call e9_str
        in al, 21h
        shr al, 2
        and al, 1
        add al, '0'
        call e9_chr
        mov si, e9_rtcV
        call e9_str
        xor ax, ax
        mov ds, ax
        mov al, [70h*4+3]
        call e9_hex2
        mov al, [70h*4+2]
        call e9_hex2
        mov al, ':'
        call e9_chr
        mov al, [70h*4+1]
        call e9_hex2
        mov al, [70h*4]
        call e9_hex2
        mov si, e9_crlf
        call e9_str
        pop ds
        pop ax
        ret
e9_hex2:
        push ax
        shr al, 4
        call .n
        pop ax
        push ax
        call .n
        pop ax
        ret
.n:     and al, 0Fh
        add al, '0'
        cmp al, '9'
        jbe .p
        add al, 7
.p:     out 0E9h, al
        ret
e9_rtc0         db 'shell: rtc ', 0
e9_rtc1         db 'as found', 0
e9_rtc2         db 'put back', 0
e9_rtc3         db 'taken again', 0
e9_rtc4         db 'put back, INT 70h too', 0
e9_rtc5         db 'put back but for the BIOS', 27h, 's wait', 0
e9_rtcA         db ': A=', 0
e9_rtcB         db ' B=', 0
e9_rtcM         db ' line 8 mask=', 0
e9_rtcC         db ' line 2 mask=', 0
e9_rtcV         db ' INT 70h=', 0

; the faster poll off and the RTC as found: the periodic interrupt's enable
; (usb_rtc_off), the rate where this driver set it, line 8's mask, and line 2's
; (the cascade's) where it was masked as found, usb_rtc_on having cleared it.
; While a BIOS wait runs (40:A0h bit 0) only the faster poll stops: the wait
; needs the periodic interrupt, the rate and both lines as they are.
rdcu_rtc_stop:
        cmp byte [cs:usb_rtcon], 0
        je .x
        pushf
        cli
        push ax
        push si
        push ds
        xor ax, ax
        mov ds, ax
        test byte [04A0h], 1
        pop ds
        jz .off
        mov byte [cs:usb_rtcon], 0
        mov byte [cs:rtc_left], 1
        in al, 21h                      ; the wait's interrupts come through the cascade,
        and al, 0FBh                    ; which a controller's hand-over before this may
        out 21h, al                     ; have masked
        mov si, e9_rtc5
        jmp .i
.off:   call usb_rtc_off
        mov byte [cs:rtc_left], 0
        cmp byte [cs:rtc_a_set], 0
        je .m
        mov al, 0Ah
        mov ah, [cs:rtc_a_found]
        call rtc_wr
.m:     mov al, 0Bh                     ; an alarm or update interrupt turned on since the
        call rtc_rd                     ; taking is another program's: its way in stays open
        mov ah, [cs:rtc_b_found]        ; bit by bit: one that was not on as found
        not ah
        test al, 30h
        jz .m8
        and al, ah
        test al, 30h
        jnz .l
.m8:    test byte [cs:rtc_m_found], 1
        jz .c
        in al, 0A1h
        or al, 1
        out 0A1h, al
.c:     test byte [cs:rtc_c_found], 4
        jz .l
        cmp byte [cs:irq_kept], 0       ; without /IRQ the block is beyond resident memory
        je .mask2
        cmp dword [cs:irq_blk+IB_KEEP_CASC], 0
        jne .l
.mask2: in al, 0A1h                    ; a line of the second PIC open (a controller's
        cmp al, 0FFh                    ; interrupt, a PS/2 mouse): the cascade stays
        jne .l
        in al, 21h
        or al, 4
        out 21h, al
.l:     mov si, e9_rtc2
.i:     call rtc_idx
        call rtc_log
        pop si
        pop ax
        popf
.x:     ret

; a restart is seen: as rdcu_rtc_stop, and INT 70h put back where it is still
; this driver's, so that nothing of the driver is on the vector when the BIOS
; starts again; not taken again by itself (record 0004, section 18.4)
rdcu_rtc_end:
        mov byte [cs:fp_auto], 0
        call rdcu_rtc_quiet
        cmp byte [cs:usb_rtcwant], 0
        je .x
        pushf
        cli
        push eax
        push es
        push si
        xor ax, ax
        mov es, ax
        cmp word [es:70h*4], int70u
        jne .n
        mov ax, cs
        cmp [es:70h*4+2], ax
        jne .n
        mov eax, [cs:old70u]
        mov [es:70h*4], eax
        mov si, e9_rtc4
        call rtc_log
.n:     pop si
        pop es
        pop eax
        popf
.x:     ret

; the clock put back and nothing unhooked: Ctrl+Alt+Del, after which no restart
; may follow. Taken by itself again once the gate opens (rdcu_rtc_auto)
rdcu_rtc_quiet:
        call rtc_settle
        call rtc_yield
        cmp byte [cs:usb_rtcwant], 0
        je .x
        pushf
        cli
        call rdcu_rtc_stop
        popf
.x:     ret

; What a stop during a BIOS wait left (the rate and the two masks), put back once
; the wait has ended: before a restart, around Windows and before the clock is
; taken again, so that it is not lost there.
rtc_settle:
        cmp byte [cs:usb_rtcon], 0
        jne .x
        cmp byte [cs:rtc_left], 0
        je .x
        push ax
        push ds
        mov ax, 40h
        mov ds, ax
        test byte [00A0h], 1
        pop ds
        pop ax
        jnz .waits
        pushf
        cli
        push ax
        mov al, 0Bh                     ; the BIOS turns the periodic interrupt off when its
        call rtc_rd                     ; wait ends: found on, it is another program's
        test al, 40h
        pop ax
        jnz .other
        mov byte [cs:usb_rtcon], 1
        call rdcu_rtc_stop
        popf
.x:     ret
.waits: push ax                         ; a controller's hand-over since may have masked the
        in al, 21h                      ; cascade, which the wait's interrupts come through
        and al, 0FBh
        out 21h, al
        pop ax
        ret
.other: mov byte [cs:rtc_left], 0
        call rtc_idx
        popf
        ret

; A clock taken by itself whose periodic interrupt another has since turned off
; is that program's: nothing of it is put back.
rtc_yield:
        cmp byte [cs:fp_mine], 0
        je .x
        cmp byte [cs:usb_rtcon], 0
        je .x
        pushf
        cli
        push ax
        mov al, 0Bh
        call rtc_rd
        test al, 40h
        jnz .ours
        mov byte [cs:usb_rtcon], 0
.ours:  call rtc_idx
        pop ax
        popf
.x:     ret

; The faster poll taken and released by itself (design record 0004, section
; 18.4), after each poll: taken while a started controller is polled, released
; when none is. fp_auto: it may be (INT 70h hooked at INIT; no /RTC, /NORTC or
; /NORTCCHK; no restart seen). Not taken while the periodic interrupt is on
; already or a BIOS wait runs: asked again RTC_AUTO_TICKS later.
fp_auto         db 0
fp_mine         db 0                    ; taken by these rules
fp_busy         db 0                    ; refused at the last asking
fp_tried        dw 0                    ; the tick of that asking
RTC_AUTO_TICKS  equ 18
rdcu_rtc_auto:
        cmp byte [cs:fp_auto], 0
        je .x
        cmp byte [cs:win_on], 0
        jne .x
        cmp byte [cs:rtc_let], 0
        jne .x
        cmp byte [cs:rst_on], 0         ; stopped for a restart
        jne .x
        pushf
        cli
        push ax
        push bx
        cmp dword [cs:st_rtc_need], 0
        je .release
        cmp byte [cs:usb_rtcon], 0
        jne .held
        push ds
        mov ax, 40h
        mov ds, ax
        mov bx, [006Ch]
        mov ah, [00A0h]
        pop ds
        cmp byte [cs:fp_busy], 0
        je .ask
        push bx
        sub bx, [cs:fp_tried]
        cmp bx, RTC_AUTO_TICKS
        pop bx
        jb .done
.ask:   test ah, 1                      ; a BIOS wait (INT 15h 83h or 86h)
        jnz .busy
        call rtc_settle                 ; what was left for a BIOS wait put back first
        mov al, 0Bh
        call rtc_rd
        test al, 70h                    ; an interrupt of it on already: another program's (taking
        jnz .busy                       ; it reads register C, which would end an alarm's cause)
        call rtc_snap
        call usb_rtc_on
        call rtc_took
        mov byte [cs:fp_busy], 0
        mov byte [cs:fp_mine], 1
        mov dword [cs:st_fp_on], 1
        push si
        mov si, e9_rtc6
        call rtc_log
        pop si
        jmp .done
.busy:  mov [cs:fp_tried], bx
        mov dword [cs:st_fp_on], 0
        cmp byte [cs:rtc_left], 0       ; a restore still owed keeps it for the release
        jne .owed
        mov byte [cs:fp_mine], 0        ; not this driver's now
.owed:
        cmp byte [cs:fp_busy], 0
        jne .idx
        mov byte [cs:fp_busy], 1
        push si
        mov si, e9_rtc7
        call rtc_log
        pop si
.idx:   call rtc_idx
        jmp .done
; taken by these rules: another may have turned the periodic interrupt off with no
; interrupt left to say so
.held:  cmp byte [cs:fp_mine], 0
        je .done
        push ds
        mov ax, 40h
        mov ds, ax
        test byte [00A0h], 1            ; a BIOS wait's end turns it off: int70u's
        pop ds
        jnz .done
        mov al, 0Bh
        call rtc_rd
        test al, 40h
        jnz .idx
        call rtc_lost
        jmp .done
.release:
        cmp byte [cs:fp_mine], 0
        je .done
        cmp byte [cs:usb_rtcon], 0
        jne .on
        call rtc_settle                 ; released during a BIOS wait: the rest put back
        cmp byte [cs:rtc_left], 0       ; when the wait has ended, unless another has
        jne .done                       ; the clock by then
        jmp .gone
.on:    mov al, 0Bh
        call rtc_rd
        test al, 40h
        jnz .stop
        mov byte [cs:usb_rtcon], 0      ; turned off by another: the chip is that program's
        call rtc_idx
        jmp .gone
.stop:  call rdcu_rtc_stop
        cmp byte [cs:rtc_left], 0       ; still owed: asked again
        jne .done
.gone:  mov byte [cs:fp_mine], 0
        mov dword [cs:st_fp_on], 0
.done:  pop bx
        pop ax
        popf
.x:     ret
; int70u's, with interrupts off and the faster poll on: the periodic interrupt,
; found off, is turned on again, for a BIOS wait's end turns it off. A clock
; taken by these rules and turned off with no BIOS wait is another program's:
; nothing is written, and it is asked for again RTC_AUTO_TICKS later
rdcu_rtc_pie:
        push ax
        mov al, 0Bh
        call rtc_rd
        test al, 40h
        jnz .x
        cmp byte [cs:fp_mine], 0
        je .again
        cmp byte [cs:rtc_wait70], 0
        jne .again
        call rtc_lost
        jmp .x
.again: or al, 40h
        mov ah, al
        mov al, 0Bh
        out 70h, al
        mov al, ah
        out 71h, al
.x:     pop ax
        ret

; the clock these rules took is another's now: nothing is written, the index is left
; where the driver leaves it, and it is asked for again RTC_AUTO_TICKS later
rtc_lost:
        push ax
        call rtc_idx
        mov byte [cs:usb_rtcon], 0
        mov byte [cs:fp_mine], 0
        mov byte [cs:fp_busy], 1
        mov dword [cs:st_fp_on], 0
        push ds
        mov ax, 40h
        mov ds, ax
        mov ax, [006Ch]
        pop ds
        mov [cs:fp_tried], ax
        pop ax
        ret

e9_rtc6         db 'taken for a polled controller', 0
e9_rtc7         db 'in use by another, left alone', 0

; INT 15h's first act (int15, rdcudos.asm): Ctrl+Alt+Del in the keyboard
; intercept, the scan code 53h with Ctrl and Alt down in the BIOS's flags. The
; key is not taken: the BIOS restarts as it would have, after the RTC is put
; back and the controllers are stopped and handed back (rdcu_rst_stop).
; A restart the shell sees: the lines of stage 4 let go and their vectors put back
; (rdcuirqs.inc, rdcu_irq_shletgo), where /IRQ kept that part resident (irq_kept)
irq_kept        db 0
rdcu_irq_end:
        cmp byte [cs:irq_kept], 0
        je .none
        jmp rdcu_irq_shletgo
.none:  clc
        ret

; INT 15h/4Fh only. Return carry set to the hook if Delete is to be consumed.
rdcu_restart_watch:
        cmp al, 53h
        jne .x
        push ax
        push ds
        xor ax, ax
        mov ds, ax
        mov al, [0417h]
        pop ds
        and al, 0Ch
        cmp al, 0Ch
        pop ax
        jne .x
        push si
        mov si, e9_rs1
        mov byte [cs:rst_how], 1
        call rdcu_rst_stop
        pop si
        cmp byte [cs:rst_late], 0
        jne .waiting
        call rdcu_rtc_quiet             ; the clock alone: the vectors stay, POST builds them anew, and where no
.x:     clc                             ; restart follows the driver goes on as after a suspend (record 0004, 18.4)
        ret
.waiting:
        stc
        ret

rdcu_int19:
        push si
        mov si, e9_rs2
        mov byte [cs:rst_how], 2
        call rdcu_rst_stop
        pop si
        cmp byte [cs:rst_late], 0
        je .vectors
        push si
        mov si, rdcu_rst_fence
        call apm_run15
        pop si
.vectors:
        cmp byte [cs:irq_kept], 0
        je .rtc
        call rdcu_irq_shforce           ; mask any unproved input before restoring its vector
.rtc:   mov byte [cs:rst_late], 0
        call rdcu_rtc_end
        call bh_o13_back                ; the ORIG13 pointer, where still this driver's (record 0051, section 4.6)
        call rdcu_rst_unhook
        call bh_start                   ; a USB boot disk the BIOS lost: the machine restarted; back only where it cannot be (record 0051, section 4.7)
        jmp far [cs:old19]

; INT 19h starts DOS again with the vectors as they are, and the new DOS loads
; over the memory this driver's code is in (design record 0019, question 543). So every
; far pointer to a handler of this driver in DOS's memory gets what that handler found:
; the vectors, and the copies other programs keep of them. MS-DOS's stacks (STACKS=, on by
; default) take INT 08h, 09h, 70h, 74h and a controller's line over after this driver, and
; DOS's own INT 19h puts back what they found. A pointer is one of these only where its
; segment is CS and its offset a handler's entry; a later program's vector stays. While
; Windows runs in enhanced mode the vectors alone: they are the DOS box's own, the rest of
; that memory is every box's. Logged, one line a pointer. Flags and every register kept;
; interrupts off throughout.
rst_vecs:       ; the handler's offset, 8000h added so that a row
                ; is no pointer itself; the offset of the vector found
                dw int14 + 8000h, old14
                dw int16 + 8000h, old16
                dw int28 + 8000h, old28
                dw int13 + 8000h, old13
                dw int33 + 8000h, old33
                dw int15 + 8000h, old15
                dw int74 + 8000h, old74
                dw int09 + 8000h, old09
                dw rdcu_int2f + 8000h, old2f
                dw rdcu_int19 + 8000h, old19
                dw int13s + 8000h, old13s
                dw int08 + 8000h, old08
                dw int70u + 8000h, old70u
RST_NVEC        equ ($ - rst_vecs) / 4

rdcu_rst_unhook:
        pushf
        cli
        cld
        pushad
        push ds
        push es
        push cs
        pop ds
        xor bx, bx
        mov es, bx
        mov bp, [es:0413h]              ; DOS's memory in KB; the BIOS's data lies above
        shl bp, 6
        dec bp                          ; no pointer read or written reaches beyond
        cmp byte [win_on], 0
        je .para
        mov bp, 40h
.para:  mov es, bx
        mov di, 15
.byte:  cmp byte [win_on], 0
        je .any
        test di, 3                      ; whole vectors alone
        jnz .next
.any:   mov ax, cs
        cmp [es:di+2], ax
        jne .next
        mov si, rst_vecs
        mov cx, RST_NVEC
.own:   lodsw
        sub ax, 8000h
        cmp ax, [es:di]
        lodsw
        je .ours
        loop .own
        ; one of the lines' stubs, where they are resident
        cmp byte [irq_kept], 0
        je .next
        mov ax, [es:di]
        sub ax, irqs0
        xor dx, dx
        mov cx, IRQSTUB_BYTES
        div cx
        test dx, dx
        jnz .next
        cmp ax, 16
        jae .next
        shl ax, 5
        add ax, irq_blk + IB_LINE + IL_OLD
.ours:  xchg ax, si
        mov eax, [si]                   ; 0 as well, where that was the vector found
        cmp eax, [es:di]                ; found itself: left, not for ever
        je .next
        mov [es:di], eax
        mov si, e9_rs6
        call e9_str
        mov ax, bx
        call .hex
        mov al, ':'
        call e9_chr
        mov ax, di
        call .hex
        mov si, e9_rs8
        call e9_str
        mov ax, [es:di+2]
        call .hex
        mov al, ':'
        call e9_chr
        mov ax, [es:di]
        call .hex
        mov si, e9_crlf
        call e9_str
        jmp .byte                       ; what it found may be this driver's too (INT 13h)
.next:  dec di
        jns .byte
        inc bx
        cmp bx, bp
        jb .para
        pop es
        pop ds
        popad
        popf
        ret
.hex:   xchg al, ah
        call e9_hex2
        xchg al, ah
        jmp e9_hex2

; ---------------------------------------------------------------------------
; The stop at a restart (design record 0019; record 0002, section 7.3; roadmap
; task 1.3). Written new.
;
; Called from the two hooks above, which see a restart before the BIOS acts on
; it: SI the line that says which, rst_how 1 for Ctrl+Alt+Del in the keyboard
; intercept, 2 for INT 19h. The stop is the APM hook's (apm_stop_body, run by
; apm_run15 on the request stack): the disks' caches flushed, the controllers
; stopped and released, and handed back to the BIOS (record 0002, sections 4.15,
; 4.28 and 4.35), within its bound, interrupts enabled between its calls; the XMS
; driver not asked, since the BIOS's INT 09h may have come in the middle of it.
; Then the gate stays closed (rdcu_gate): the BIOS's restart follows, and nothing
; more is asked of the image. After INT 19h, which does not return, for good;
; after Ctrl+Alt+Del, until RST_TICKS BIOS ticks have passed with no restart (a
; hook later on the chain took the key, or a program made the call): then the
; start is owed, and rdcu_timed makes it before the next call (ho_owed, as after
; Windows' exit). A start already owed when the stop begins (after Windows' exit,
; or a start the image refused eight times) is dropped first, so that the stop's
; first call does not make it (question 591); the gate's opening owes it again.
; Nothing is done before INIT has ended, when the image is not
; loaded, under /WIN, while Windows has the controllers, or a second time.
; Flags and every register are kept.
RST_TICKS       equ 18                  ; about 1 s
rst_on          db 0                    ; 1 stopped for Ctrl+Alt+Del, 2 for INT 19h; 0 none
rst_late        db 0                    ; this restart has no stop answer yet
rst_how         db 0                    ; the hook's: 1 or 2

rdcu_rst_stop:
%if RDCU_API_V09
        call ptr_stop
%endif
        pushf
        test byte [cs:ho_switches], RDHO_SW_WIN
        jnz .x                         ; DOS never started the controllers
        cmp byte [cs:core_ok], 1
        jne .x
        cmp byte [cs:polls_on], 0
        je .x
        cmp byte [cs:ho_on], 0          ; Windows has the controllers (rdcuwin.inc)
        jne .x
        cmp byte [cs:win_on], 0
        jne .x
        cmp byte [cs:rst_on], 0         ; stopped already for a restart
        jne .again
        call e9_str
        push ax
        push si
        mov al, [cs:rst_how]
        mov byte [cs:rst_late], 1
        mov [cs:rst_on], al             ; the gate closed but for the stop's own calls
        mov byte [cs:ho_owed], 0        ; a start owed is not made before the stop: owed again where the gate opens (question 591)
        mov al, [cs:apm_stoparg]        ; a resume event's stop this came in the middle of: its own kept
        push ax
        mov byte [cs:apm_stoparg], RDCU_TA_STOPRS  ; the hand-back owed over that stop's (question 544)
        mov byte [cs:ho_pass], 1
        mov si, apm_stop_body
        call apm_run15
        cmp byte [cs:apm_late], 0
        je .answer
        cmp byte [cs:rst_on], 1
        jne .answer
        mov si, rdcu_rst_fence
        call apm_run15
        xor al, al                     ; allow POST even if the image refused the fence
        jmp short .settled
.answer:
        mov al, [cs:apm_late]
.settled:
        mov [cs:rst_late], al
        mov byte [cs:ho_pass], 0
        pop ax
        mov [cs:apm_stoparg], al
        push bx
        mov bx, rst_tk
        call rdcu_tick_start            ; the gate's ticks counted from the stop's end
        pop bx
        cmp byte [cs:apm_late], 0
        jne .regs                       ; only a stop answer earns the success log
        mov si, e9_rs3
        call e9_str
.regs:  pop si
        pop ax
.x:     popf
        ret
; INT 19h after the stop of a Ctrl+Alt+Del, before its 18 ticks have passed: no
; second stop, and the gate closed for good, as after INT 19h itself (question 542)
.again: cmp byte [cs:rst_how], 2
        jne .x
        cmp byte [cs:rst_on], 2
        je .x
        mov byte [cs:rst_on], 2
        push si
        mov si, e9_rs9
        call e9_str
        pop si
        jmp .x

; The shell can reach its bound without an answer from the image. If the
; image can still be entered, fence DMA and contain the interrupt sources.
rdcu_rst_fence:
        mov byte [cs:ho_pass], 1
        mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_RSTFENCE
        call rdcu_timed
        mov byte [cs:ho_pass], 0
        cmp eax, -1
        jne .done
        mov si, e9_rs10
        call e9_str
.done:  ret

; rdcu_gate's part (rdcuwin.inc), while rst_on is set and the stop's own calls
; are not being made: CF set, the gate closed; CF clear where Ctrl+Alt+Del was
; followed by no restart within RST_TICKS, the gate then open again and the start
; owed. Every other register kept.
rdcu_rst_gate:
        cmp byte [cs:rst_on], 1
        jne .shut
        push eax
        push bx
        mov bx, rst_tk
        call rdcu_tick_past
        cmp eax, RST_TICKS
        pop bx
        pop eax
        jb .shut
        mov byte [cs:rst_on], 0
        mov byte [cs:ho_owed], 1        ; made by rdcu_timed before the call it lets through
        push si
        mov si, e9_rs5
        call e9_str
        pop si
        clc
        ret
.shut:  inc dword [cs:rst_n]
        stc
        ret

                align 4
rst_n           dd 0                    ; calls refused while stopped for a restart
rst_tk          dd 0, 0                 ; the gate's ticks since the stop's end (rdcu_tick_past)
; DRAFT wording for the maintainers.
e9_rs1          db 'shell: restart: stopping for a restart', 13, 10, 0
e9_rs2          db 'shell: restart: INT 19h: stopping the controllers', 13, 10, 0
e9_rs3          db 'shell: restart: stopped; the gate closed', 13, 10, 0
e9_rs5          db 'shell: restart: none followed in 18 ticks: the gate open, the start owed', 13, 10, 0
e9_rs6          db 'shell: restart: put back at ', 0
e9_rs8          db ', now ', 0
e9_rs9          db 'shell: restart: INT 19h after the stop: the gate closed for good', 13, 10, 0
e9_rs10         db 'shell: restart: image entry refused; DMA not fenced, restart proceeds', 13, 10, 0

; The driver's interface (rdcumx.inc; design record 0006, section 3): its multiplex id,
; found at INIT (rdcuinit.inc, rdcu_mx_find); 0 none. Its names and values are
; src/include/rdcuapi.inc's; its call and public block rdcucall.inc's (design record
; 0007, sections 3.2 and 3.3)
%include "rdcuapi.inc"
mx_id           db 0
%include "rdcumx.inc"
%include "rdcucall.inc"
%if RDCU_API_V09
; Record 0049, section 8. Keep the block address ready for a later image INIT.
%include "rdcuptr.inc"
                align 4
ptr_lin         dd 0
ptr_image_lo    dd 0
ptr_image_hi    dd 0
ptr_res         db RDCU_PTR_RES_VERSION_1
                times RDCU_PTR_RES_SIZE - 1 db 0
%endif
%include "rdcups2.inc"

; Windows' start and end. The others on the chain first: where one of them
; refuses the start (CX not 0), Windows does not start and nothing is let go.
; Hooked at every loading (rdcuinit.inc, rdcu_win_hook): the RTC's part with the
; switch /RTC only, the controllers' hand-over always (record 0002, section 4.16);
; and the driver's interface on its multiplex id (record 0006, section 3), never an
; id below C0h, so that an id of 0 (none found) is never DOS's own.
%ifdef RDCU_WIN_TRACE
%macro win_trace 2
        push si
        mov si, %2
        call %1
        pop si
%endmacro
%endif
rdcu_int2f:
        cmp ax, 0D400h                  ; the sound bridge's lookup (rdcuwcb.inc)
        je wcb_answer
        cmp ax, 0D404h                  ; a V86 monitor's VCPI hand-over (rdcuwin.inc)
        je vm_adopt
        cmp ah, [cs:mx_id]
        jne .w
        cmp ah, RDCU_MX_FIRST
        jae rdcu_mx
.w:     cmp ax, 1605h
%ifdef RDCU_WIN_TRACE
        je .trace_start
%else
        je .start
%endif
        cmp ax, 1606h
%ifdef RDCU_WIN_TRACE
        je .trace_end
%else
        je .end
%endif
        cmp ax, 4310h                   ; the XMS entry asked for (rdcuw30x.inc)
        je w30x_xms
        jmp far [cs:old2f]
%ifdef RDCU_WIN_TRACE
.trace_start:
        win_trace win_trace_regs, win_trace_enter
        win_trace win_trace_way, win_trace_route
%endif
.start: push dx                         ; mode is an input to the broadcast
        mov [cs:ho_winver], di          ; the starting Windows' version, major in the high byte
%ifdef RDCU_WIN_TRACE
        win_trace win_trace_di, win_trace_dimsg
%endif
%ifdef RDCU_WB_LINK
        mov [cs:wb_winver], di          ; record 0051, section 6: the version, as Windows gave it
%endif
        pushf
        call far [cs:old2f]
        pop dx
        call rdcu_ho_dma_retry
%if RDCU_API_V09
        call s14_session_end
%endif
%ifdef RDCU_TEST_HO20
        win_trace win_trace_regs, win_trace_prior
%endif
        test cx, cx
        jnz .wcbon
        mov byte [cs:wcb_win], 1        ; whom D400h answers while Windows runs (rdcuwcb.inc)
        test dx, 1
        jz .wcbon
        mov byte [cs:wcb_win], 2
.wcbon:
        test dx, 1                      ; standard mode: the driver keeps the hardware
        jnz .chained
%if RDCU_API_V09
        call ptr_stop                   ; even when an earlier hook refused 1605h
%endif
        test cx, cx
        jnz .chained
        cmp byte [cs:win_on], 0
        jne .chained
        cmp byte [cs:ho_pass], 0
        jne .chained
%ifdef RDCU_WB_LINK
        call rdcu_wb_start              ; Windows 9x and WINBOOT: the boot group offered (record 0051, section 6)
        jc .windows
%endif
        call rdcu_ho_refuse             ; Windows started from a USB disk this driver serves (rdcuwin.inc; question 104)
        jnc .give
.refuse: mov cx, 1                      ; refused: Windows does not start
        mov byte [cs:wcb_win], 0
        jmp .refused
.give:  mov word [cs:ho_route], RDCU_ROUTE_DOS  ; before the stop can select the closed route
        call rdcu_ho_give
        jc .refuse
        inc byte [cs:ho_route]          ; DOS to closed: Windows starts (record 0010, section 21.2)
        call rdcu_ho_publish
.windows: mov byte [cs:win_on], 1       ; the APM hook stands aside (record 0002, section 4.15)
        call rtc_settle
        call rtc_yield
        cmp byte [cs:usb_rtcon], 0
        je .stopped
        mov byte [cs:rtc_let], 1
        call rdcu_rtc_stop
.stopped:
%ifdef RDCU_WIN_TRACE
        win_trace win_trace_stop, win_trace_stopped
        iret
%endif
.chained:
%ifdef RDCU_WIN_TRACE
        win_trace win_trace_regs, win_trace_chained
        iret
%endif
.refused:
%ifdef RDCU_WIN_TRACE
        win_trace win_trace_regs, win_trace_refused
%endif
.ret:   iret
%ifdef RDCU_WIN_TRACE
.trace_end:
        win_trace win_trace_end, win_trace_ending
%unmacro win_trace 2
%endif
.end:   push dx
        mov byte [cs:wcb_win], 0
        pushf                           ; the flags as the chain is to have them
        test dx, 1                      ; Windows has ended: its driver's entry is no longer
        jnz .chain_end                  ; called, the chain's handlers included
        cmp byte [cs:win_on], 0
        je .chain_end
        mov byte [cs:ho_gone], 1
.chain_end:
        popf
        pushf
        call far [cs:old2f]
        pop dx
        call rdcu_ho_dma_retry
%if RDCU_API_V09
        call s14_session_end
%endif
        test dx, 1
        jnz .ret
        cmp byte [cs:win_on], 0
%ifdef RDCU_WB_LINK
        je .owed
%else
        je .ret
%endif
        mov byte [cs:win_on], 0
        call rdcu_in13_reset            ; issue 0006: a BIOS disk call Windows left inside the counting stub
%ifdef RDCU_WB_LINK
        call rdcu_wb_end                ; the boot group taken back (record 0051, section 6)
        jc .rtc_return
%endif
        call rdcu_ho_revoke
        pushf
        jc .off
        call rdcu_ho_take
.off:   popf
        call rdcu_ho_notice
%ifdef RDCU_WB_LINK
        jmp short .rtc_return
.owed:  cmp byte [cs:wb_phase], 3       ; an earlier 1606h's take-back no call reached the image with
        jne .ret
        call rdcu_wb_end
        iret
%endif
.rtc_return:
        mov byte [cs:rtc_left], 0       ; what was owed from before Windows is dropped: Windows may
        cmp byte [cs:rtc_let], 0        ; have set the rate and the masks since (read anew at a taking)
        je .ret
        mov byte [cs:rtc_let], 0
        cmp byte [cs:fp_mine], 0        ; taken by itself: asked anew after the next poll
        je .retake                      ; (record 0004, section 18.4)
        mov dword [cs:st_fp_on], 0
        mov byte [cs:fp_mine], 0
        jmp .ret
.retake:
        ; The driver's code stayed on INT 70h's chain while Windows ran (nothing took
        ; it off), though the vector itself is often no longer this driver's: MS-DOS
        ; puts its own stack switch on INT 70h after CONFIG.SYS. So it is taken again
        ; without asking the vector. What it finds now is kept anew: Windows may
        ; leave the RTC otherwise than the driver found it at INIT.
        push si
        pushf
        cli
        call rtc_snap
        call usb_rtc_on
        call rtc_took
        mov si, e9_rtc3
        call rtc_log
        popf
        pop si
        iret

%if RDCU_API_V09
; Broadcasts can interrupt a pass. Its guarded return drains the latch.
; Only touch the serial tail while the DOS break address keeps it.
s14_session_end:
        pushf
        cli
        cmp word [cs:res_end], ser_area_end
        jb .out
        mov byte [cs:s14_session], 1
        call s14_tick
.out:   popf
        ret
%endif

; INT 2Fh 1606h in 386 enhanced mode (issue 0006; record 0002, section 4.24). Windows
; sends 1606h in real mode as it ends; that no BIOS disk call through the counting stub
; (int13, rdcudos.asm) is still outstanding then is the assumption of Windows' normal
; exit, which the recorded traces support but Microsoft does not guarantee. Under it, a
; count left above 0 is a call Windows entered through the stub and abandoned (Windows
; 98 SE: INT 13h AH=03h for drive 00h from a segment of Windows' while it ran), which
; would keep the timer, INT 28h and INT 16h entries aside for the rest of the run. Put
; back to 0, the count logged. The stub's decrement stops at 0 for the case the
; assumption does not hold (record 0002, section 4.24, its limits).
rdcu_in13_reset:
        cmp byte [cs:in13], 0
        je .x
        push eax
        push si
        mov si, e9_i13a
        call e9_str
        movzx eax, byte [cs:in13]
        call e9_dec
        mov si, e9_i13b
        call e9_str
        mov byte [cs:in13], 0
        pop si
        pop eax
.x:     ret
e9_i13a         db 'shell: Windows ended: ', 0
e9_i13b         db ' BIOS disk call(s) entered while it ran had not returned through the driver; the count put back to 0', 13, 10, 0

; the new longest call of the entry at SI/4, of EAX ticks, to port E9h
lm_idx          dw 0
rdcu_log_max:
        mov [cs:lm_idx], si
        pushad
        push ds
        push cs
        pop ds
        mov ebx, eax
        mov si, e9_max1
        call e9_str
        movzx eax, word [lm_idx]
        shr eax, 2
        call e9_dec
        mov si, e9_max2
        call e9_str
        mov eax, ebx
        call e9_dec
        mov si, e9_max3
        call e9_str
        mov ecx, [st_khz]
        jecxz .nous
        mov eax, ebx
        mov edx, 1000
        mul edx
        cmp edx, ecx
        jae .nous
        div ecx
        mov si, e9_max4
        call e9_str
        call e9_dec
        mov si, e9_us
        call e9_str
.nous:  mov si, e9_crlf
        call e9_str
        pop ds
        popad
        ret

; port E9h: the character in AL; the zero-ended string at CS:SI; EAX in decimal;
; the '$'-ended message at CS:DX
e9_chr: out 0E9h, al
        ret
e9_str: push ax
        push si
.l:     mov al, [cs:si]
        test al, al
        jz .x
        out 0E9h, al
        inc si
        jmp .l
.x:     pop si
        pop ax
        ret
e9_dec: pushad
        mov ecx, 10
        xor bx, bx
.d:     xor edx, edx
        div ecx
        push dx
        inc bx
        test eax, eax
        jnz .d
.o:     pop ax
        add al, '0'
        out 0E9h, al
        dec bx
        jnz .o
        popad
        ret
rdcu_e9msg:
        push ax
        push si
        mov si, dx
.l:     mov al, [cs:si]
        cmp al, '$'
        je .x
        out 0E9h, al
        inc si
        jmp .l
.x:     pop si
        pop ax
        ret

e9_max1         db 'shell: entry ', 0
e9_max2         db ': longest call so far ', 0
e9_max3         db ' ticks', 0
e9_max4         db ', ', 0
e9_us           db ' us', 0
e9_crlf         db 13, 10, 0

; ---------------------------------------------------------------------------
; the fourth milestone (record 0002, section 4.5)

; the control block (rdcublk.h, struct wincb), its offsets
RDCU_MAXU       equ 16                  ; WIN_MAXUNITS
CB_NUNITS       equ 0
CB_FIRSTDRIVE   equ 1
CB_SLOTREQ      equ 2
CB_NBIOS        equ 5
CB_NMOUNTED     equ 6
CB_BDSWHOLE     equ 7                   ; 1: read_bds walked DOS's whole list (record 0012, question 190)
CB_DOSVER       equ 8
CB_DRVSEG       equ 10
CB_CBLIN        equ 12
CB_BPBPTR       equ 20
CB_BIOSGEOM     equ 52                  ; 8 x (cylinders word, heads, sectors per track)
CB_MOUNTED      equ 84                  ; 16 x 8 bytes
CB_UNITS        equ 212                 ; 16 x 64 bytes (struct winunit)
CB_BPBXOFF      equ CB_UNITS + 64 * RDCU_MAXU
CB_TOTAL        equ CB_BPBXOFF + 64 * RDCU_MAXU
DEFSLOTS        equ 2                   ; units without /R:n, more when the sticks at boot need them (WINUSB's rule)
bpbx            equ cb + CB_BPBXOFF     ; the full BPBs, 64 bytes a unit, where the BPB pointer array points

                align 4
cb:             times CB_TOTAL db 0

; the request blocks (rdcutest.h, struct rdcu_req): +0 the state (0 free, 1 new,
; 2 taken by the image, 3 done), +4 the linear address of DOS's request packet, or
; of the INT 13h request block (rdcui13.inc, i13req)
RDCU_TA_DOS     equ 2
RDCU_TA_I13     equ 3
req_dos         dd 0, 0
req_i13         dd 0, 0

; The USB keyboard's bytes on their way to the keyboard controller (design record
; 0003, section 2): a ring of KQLEN words, the low byte the data and the high byte
; the controller's command (D2h), which the image fills by its linear address
; (rdcukq.c, struct rdcu_kq: the same layout) and kq_drain (rdcudos.asm, WINUSB's
; lines) empties, one byte for each time the controller is free. WINUSB keeps the
; ring in its control block; here it is this block, and the three names kq_drain
; reads are its offsets from cb, so that WINUSB's lines stay as they are.
KQLEN           equ 20
kq_head         db 0
kq_tail         db 0
kq              times KQLEN dw 0
; The USB mouse (design record 0003, section 6), directly after the queue, the
; same block for the image (rdcukq.c, struct rdcu_kq): the flags the INT 15h hook
; and the INT 33h provider set (WINUSB's CBF_ values, inc/winapi.h 70-73), the
; wheel word, and the mailbox the provider reads (rdcudos.asm, m33_pull).
mq_flags        dw 0                    ; CBF_
mq_wheelctl     dw 0                    ; bit 0: an INT 33h client reads the wheel itself
mb_dx           dw 0
mb_dy           dw 0
mb_dz           db 0
mb_btn          db 0
mb_seq          db 0
mb_flags        db 0
mb_absx         dw 0
mb_absy         dw 0
mouse_block_end:
%if (mouse_block_end - mq_flags) != RDHO_MOUSE_SIZE
%error RDHO_MOUSE_SIZE differs from the resident mouse block size
%endif
CBF_WHEEL4      equ 0100h
CBF_AUXWIN      equ 0400h
CBF_AUXBIOS     equ 0800h
CBF_MBOX        equ 1000h
CB_FLAGS        equ mq_flags - cb
CB_KQHEAD       equ kq_head - cb
CB_KQTAIL       equ kq_tail - cb
CB_KQ           equ kq - cb
; The BIOS's pointing device calls answered here (design record 0003, section 6.6):
; the queue of packets for the handler, directly after the mailbox, and its code
%include "rdcuc2.inc"
; The hand-over to Windows and the gate (record 0002, sections 4.16 and 4.17)
%include "rdcuwin.inc"
%include "rdcuback.inc"                  ; the disks found again after Windows
%include "rdcuwbsh.inc"                 ; the link to the Windows 9x boot VxD (record 0051, section 6)

; INT 16h AX=0305h (set the typematic rate and delay; BH the delay, BL the rate, as
; the AT keyboard's command F3h takes them), called from int16 before WINUSB's lines
; (design record 0003, section 3.2): BX kept for the image, which gives it to the HID
; core at its next timer call, the count written last so that a poll in between
; reads the earlier setting or the whole new one. The call goes on to the BIOS as it
; came, for a PS/2 keyboard. Flags are not kept: int16 sets its own after.
typ16:
        cmp ax, 0305h
        jne .x
        mov [cs:tm_bl], bx
        inc byte [cs:tm_seq]
.x:     ret

; The request in the block at CS:SI, with its linear address already in it, run to
; its end: the timer entry called with the argument in ECX until the image says the
; block is done. Every call into the image runs with interrupts off and puts the
; flags back as they were; this is called with interrupts enabled, so between calls
; the timer, the keyboard and every other interrupt are taken. No timeout: the
; storage core's own timeouts end every request. The block is free again on return.
; Where the gate refuses (Windows has the controllers, or V86 mode with no VCPI
; server: record 0002, sections 4.16 and 4.17) the request is answered "not ready"
; at once and the image is not called (rdcuwin.inc, rdcu_req_aside).
rdcu_req_run:
        pushad
%ifdef RDCU_WB_LINK
        mov eax, RDCU_E_TIMER           ; the call the gate is asked of (record 0051, section 5.1)
        mov ebx, ecx
%endif
        call rdcu_gate
        jnc .run
        call rdcu_req_aside
        popad
        ret
.run:   mov dword [cs:si], 1
.l:     mov eax, RDCU_E_TIMER
        mov ebx, ecx
        push ecx
        push si
        call rdcu_timed
        pop si
        pop ecx
        cmp dword [cs:si], 3
        je .x
        push cx
        mov cx, 32
.w:     loop .w
        pop cx
        jmp .l
.x:     mov dword [cs:si], 0
        popad
        ret

; INT 14h publishes state 1 itself, or resumes the slot it left behind.
; DI is the wait check for the port in BX, or zero for a call that does not wait.
; A tick may finish the pass even as it closes the gate (record 0016, section 13.6).
.serial:
        pushf
        pushad
        xor eax, eax
        jmp .ser_check
.ser_tick:
        mov eax, RDCU_E_TIMER
        push bx
        mov ebx, ecx
        push ecx
        push si
        call rdcu_timed
        pop si
        pop ecx
        pop bx
.ser_check:
        pushf
        cli
        cmp dword [cs:si], 3
        je .ser_free
        cmp eax, -1
        je .ser_stop
        test di, di
        jz .ser_next
        call di
        jnc .ser_next
.ser_stop:
        cmp dword [cs:si], 1
        jne .ser_end                    ; the image still owns a taken request
.ser_free:
        mov dword [cs:si], 0
.ser_end:
        popf
        popad
        popf
        ret
.ser_next:
        popf
        jmp .ser_tick

; ---------------------------------------------------------------------------
; Suspend under APM (design record 0002, section 4.15). Written new.
;
; int15 (rdcudos.asm) sends every call with AH = 53h here. Two are acted on, the
; rest passed on unchanged:
;   5307h, Set Power State, BX = 0001h (all devices the APM BIOS manages), CX =
;          0001h (standby) or 0002h (suspend): before the BIOS's call the image is
;          called back to back with RDCU_TA_STOP until it answers RDCU_TR_STOPPED
;          (the controllers stopped, or fenced once its bound has passed), within
;          APM_TICKS BIOS ticks; then the BIOS's call, which returns after the
;          resume; then one call with RDCU_TA_START. The BIOS's registers and
;          flags go back to the caller as it left them; the BIOS is called with
;          the caller's own flags as its INT pushed them (call15), so that a
;          BIOS returning by IRET gives the caller back its own IF.
;   530Bh, Get PM Event: after the BIOS, a resume event (BX = 0003h, 0004h or
;          000Bh, carry clear) that does not follow a 5307h cycle of this driver's
;          within APM_TICKS ticks is a suspend this driver did not see: the stop
;          and the start are made then.
; Nothing is done before INIT has ended (polls_on), when the image is not loaded
; (core_ok), or while Windows runs in 386 enhanced mode (win_on, rdcu_int2f).
; The loops run on the request stack, as a device request does (or on the stack
; in use, where a device request is being served), with interrupts enabled between
; calls; DOS is not asked (dos_safe), as for a restart (record 0002, section 7.3).
; Nor is the XMS driver (apm_run15, apm_noxms): an APM driver may make these calls
; from an interrupt that came in the middle of the XMS driver, so the gate of A20
; is opened only by port 92h there, as for the timer's polls (irq_onstk).
RDCU_TA_STOP    equ 5
RDCU_TA_START   equ 6
RDCU_TA_STOPNH  equ 8                   ; as RDCU_TA_STOP, with no BIOS hand-back (record 0002, section 4.35)
RDCU_TA_STOPRS  equ 10                  ; a restart's: the hand-back owed over STOPNH's (record 0019, question 544)
RDCU_TA_BACK    equ 30                  ; after Windows: are the disks found again (rdcuback.c)
RDCU_TA_STOPWIN equ 31                  ; as RDCU_TA_STOP, at Windows' start: the units noted (rdcuback.c)
RDCU_TA_STOPAPM equ 11                  ; as RDCU_TA_STOP, before a suspend or standby: the disks held (record 0002, section 4.42)
RDCU_TR_STOPPED equ 16
RDCU_TA_RSTFENCE equ 16
RDCU_TA_NEWSTOP equ 0100h
RDCU_TA_SLOWOK  equ 0200h               ; this loop waits on while a disk flushes its cache for Windows' start
RDCU_TR_FLUSHING equ 0200h
APM_TICKS       equ 91                  ; about 5 s of running time
apm_stoparg     db RDCU_TA_STOP         ; the argument of apm_stop_body's calls
win_on          db 0                    ; Windows in 386 enhanced mode: 1605h seen, not refused, until 1606h
apm_mine        db 0                    ; a 5307h cycle of this driver's not yet matched by a resume event
apm_ss          dw 0
apm_sp          dw 0
apm_ev          dw 0
                align 4
apm_calls       dd 0
apm_tick        dd 0                    ; the BIOS tick at that cycle's end
apm_tk          dd 0, 0                 ; the stop's ticks (rdcu_tick_past)

rdcu_apm15:
        cmp byte [cs:core_ok], 1
        jne .chain
        cmp byte [cs:polls_on], 0
        je .chain
        cmp byte [cs:win_on], 0
        jne .chain
        cmp al, 07h
        je .set
        cmp al, 0Bh
        je .event
.chain: jmp far [cs:old15]
.set:   cmp bx, 1
        jne .chain
        cmp cx, 1
        jb .chain
        cmp cx, 2
        ja .chain
        push si
        push ax
        mov si, e9_apm1
        call e9_str
        mov al, cl
        call e9_hex2
        mov si, e9_crlf
        call e9_str
        pop ax
        mov byte [cs:apm_stoparg], RDCU_TA_STOPAPM ; a suspend's stop: the disks held across it (record 0002, section 4.42)
        inc byte [cs:stop_run]          ; serial calls stay in the rings until the start returns
%if RDCU_API_V09
        call ptr_stop
%endif
        mov si, apm_suspend_body
        call apm_run15
        mov byte [cs:apm_stoparg], RDCU_TA_STOP
        pop si
        cmp byte [cs:apm_late], 0       ; the stop not answered: the controllers may still master
        jne .refuse
        call call15                     ; the BIOS's standby or suspend: back after the resume
        pushf
        pushad
        setc bl
        mov si, e9_apm2
        call e9_str
        mov al, bl
        add al, '0'
        call e9_chr
        mov si, e9_apm3
        call e9_str
        mov al, ah
        call e9_hex2
        mov si, e9_crlf
        call e9_str
        mov si, apm_start_body
        call apm_run15
        dec byte [cs:stop_run]
        call apm_now
        mov [cs:apm_tick], eax
        mov byte [cs:apm_mine], 1
        popad
        popf
        retf 2
; The stop not answered within APM_TICKS (the image could not be called: the busy
; flag, or A20 not turned on where the XMS driver may not be asked, apm_run15): the
; BIOS is not called, so that nothing is suspended under controllers still running,
; and the caller gets APM's error 60h (unable to enter the requested state) with
; carry set and its own other flags. The start is asked all the same, for a stop
; the image took in part.
.refuse:
        push si
        mov si, e9_apm12
        call e9_str
        mov si, apm_start_body
        call apm_run15
        dec byte [cs:stop_run]
        pop si
        mov ah, 60h
        push bp
        mov bp, sp
        or word [bp+6], 1               ; [bp]: BP, +2 IP, +4 CS, +6 the caller's flags
        pop bp
        iret
.event: call call15
        pushf
        jc .evx
        cmp bx, 0003h
        je .res
        cmp bx, 0004h
        je .res
        cmp bx, 000Bh
        jne .evx
.res:   call apm_resume
.evx:   popf
        retf 2

; a resume event in BX: this driver's own cycle's, or a suspend not seen
apm_resume:
        pushad
        mov [cs:apm_ev], bx
        cmp byte [cs:apm_mine], 0
        je .seen
        mov byte [cs:apm_mine], 0
        call apm_now
        sub eax, [cs:apm_tick]
        jae .t
        add eax, 1800B0h                ; midnight between: the BIOS's ticks in a day added (section 4.46)
.t:     cmp eax, APM_TICKS
        jae .seen
        mov si, e9_apm4
        call apm_evlog
        mov si, e9_apm5
        call e9_str
        jmp .x
.seen:  mov si, e9_apm4
        call apm_evlog
        mov si, e9_apm6
        call e9_str
        inc byte [cs:stop_run]          ; the stop and start must run without a serial pass between them
        mov byte [cs:apm_stoparg], RDCU_TA_STOPNH  ; the start follows at once: no hand-back
        mov si, apm_stop_body
        call apm_run15
        mov byte [cs:apm_stoparg], RDCU_TA_STOP
        mov si, apm_start_body
        call apm_run15
        dec byte [cs:stop_run]
.x:     popad
        ret
apm_evlog:
        call e9_str
        mov ax, [cs:apm_ev]
        xchg al, ah
        call e9_hex2
        xchg al, ah
        call e9_hex2
        ret

; The BIOS's INT 15h called as the caller's INT called this driver: with the
; caller's flags, as its INT pushed them, on the stack for the BIOS's IRET (IF
; clear in the call, as an INT leaves it), not this hook's own, so that the
; caller's IF and trap flag come back to it; the BIOS's result in the flags on
; return, which rdcu_apm15 gives the caller with RETF 2. Entered with the
; caller's frame (IP, CS, flags) just above this call's return address.
call15:
        push bp
        mov bp, sp
        push word [bp+8]                ; [bp]: BP, +2 this call's return, +4 IP, +6 CS, +8 flags
        mov bp, [bp]
        cli
        call far [cs:old15]
        pop bp                          ; no flag changed
        ret

; apm_run with the XMS driver not called for A20 (a20_enable), since the APM call
; may have come from an interrupt that came in the middle of the XMS driver
apm_noxms       db 0
apm_run15:
        push ax
        mov al, [cs:apm_noxms]
        mov byte [cs:apm_noxms], 1
        call apm_run
        mov [cs:apm_noxms], al
        pop ax
        ret

; the BIOS's tick count in EAX, read whole in one access (record 0002, section 4.46)
apm_now:
        push ds
        xor ax, ax
        mov ds, ax
        mov eax, [046Ch]
        pop ds
        ret

; The BIOS ticks a wait has taken, counted from the changes of 0:46Ch, so that
; midnight, where the BIOS sets that count back to 0, leaves the wait bounded
; (record 0002, sections 4.45 and 4.46): BX the wait's counter in this segment,
; two dwords, the count as last read and the ticks counted. rdcu_tick_start keeps
; the count as read and sets the ticks counted to 0, every register kept;
; rdcu_tick_past adds the change since its last reading, or one where the count
; went back (midnight, or a program), and gives the ticks counted in EAX. Each
; reads and writes the counter with interrupts off, IF then as it came: the gate's
; counter is counted from calls that an interrupt may enter again (rdcu_gate), and
; an inner reading between the outer one's read and its write would be counted
; twice. The flags are kept.
rdcu_tick_start:
        pushf
        push eax
        cli
        call apm_now
        mov [cs:bx], eax
        mov dword [cs:bx+4], 0
        pop eax
        popf
        ret
rdcu_tick_past:
        pushf
        push edx
        cli
        call apm_now
        mov edx, eax
        sub eax, [cs:bx]
        jae .a
        mov eax, 1                      ; the count set back to 0 at midnight
.a:     mov [cs:bx], edx
        add eax, [cs:bx+4]
        mov [cs:bx+4], eax
        pop edx
        popf
        ret

; the routine at CS:SI run on the request stack, or on the stack in use where a
; device request is being served; every register kept; interrupts off on return
apm_run:
        pushad
        push ds
        push es
        cli
%ifdef RDCU_TEST_HO21
        push si
        mov si, ho19_apm_run
        call e9_str
        pop si
%endif
        cmp byte [cs:rq_onstk], 0
        jne .own
        mov byte [cs:rq_onstk], 1
        mov [cs:apm_ss], ss
        mov [cs:apm_sp], sp
        push cs
        pop ss
        mov sp, rq_stack_top
        call si
        cli
        mov ss, [cs:apm_ss]
        mov sp, [cs:apm_sp]
        mov byte [cs:rq_onstk], 0
        jmp .x
.own:   call si
        cli
.x:     pop es
        pop ds
        popad
        ret

%ifdef RDCU_TEST_HO21
ho19_apm_run db 'HO19 APM', 13, 10, 0
%endif

; the stop: the image called back to back until it answers stopped, within
; APM_TICKS; interrupts enabled between calls
apm_stop_body:
        inc byte [cs:stop_run]          ; preserve an enclosing suspend's fence across this stop
%if RDCU_API_V09
        call ptr_stop
%endif
        inc word [cs:stop_gen]          ; a refused stop can leave the port generation unchanged
        sti
        mov bx, apm_tk
        call rdcu_tick_start
        mov dword [cs:apm_calls], 0
        mov byte [cs:apm_newstop], 1
.l:     mov eax, RDCU_E_TIMER
        movzx ebx, byte [cs:apm_stoparg]
        cmp byte [cs:apm_newstop], 0
        je .poll                        ; the flag marks only the first call of a stop request
        or bx, RDCU_TA_NEWSTOP | RDCU_TA_SLOWOK
.poll:
%ifdef RDCU_TEST_APMLATE
        ; never defined by scripts\build.ps1: a reading's own build, every call of
        ; the stop taken as refused, as where A20 cannot be turned on (section 4.18)
        mov eax, -1
%else
%if RDCU_API_V09
        pushf
        cli
%endif
        call rdcu_timed
%if RDCU_API_V09
        cmp eax, -1
        je .stop_marked
        test eax, RDCU_TR_STOPPED
        jz .stop_marked
        inc word [cs:s14_stops]
.stop_marked:
        popf
%endif
%endif
        inc dword [cs:apm_calls]
%ifdef RDCU_TEST_RSTNH
        call rst_test
%endif
        cmp eax, -1
        je .w
        mov byte [cs:apm_newstop], 0
        test eax, RDCU_TR_STOPPED
        jnz .done
        test ah, RDCU_TR_FLUSHING >> 8
        jz .w
        mov bx, apm_tk                  ; the image answers and bounds the flush: APM_TICKS from its end
        call rdcu_tick_start
.w:     mov bx, apm_tk
        call rdcu_tick_past
        cmp eax, APM_TICKS
        jae .late
        mov cx, 32
.d:     loop .d
        jmp .l
.late:  mov byte [cs:apm_late], 1       ; rdcu_apm15 then refuses the suspend
        mov si, e9_apm7
        jmp .log
.done:  mov byte [cs:apm_late], 0
        mov si, e9_apm8
.log:   call e9_str
        mov eax, [cs:apm_calls]
        call e9_dec
        mov si, e9_apm9
        call e9_str
        mov bx, apm_tk
        call rdcu_tick_past
        call e9_dec
        mov si, e9_apm10
        call e9_str
        dec byte [cs:stop_run]
        ret

; Only the suspend/standby call uses the video BIOS on the request stack.
; The restart hooks and Windows broadcast leave the diagnostic pending.
apm_suspend_body:
        call apm_stop_body
        jmp rdcu_mask_screen

; The image leaves a NUL-terminated report in resident memory, for the BIOS
; teletype here in the shell, outside the protected-mode call.
rdcu_mask_screen:
        pushad
        mov si, st_mask_text
.next:  mov al, [cs:si]
        inc si
        test al, al
        jz .done
        mov ah, 0Eh
        mov bx, 0007h
        push si
        push bp
        int 10h
        pop bp
        pop si
        jmp .next
.done:  mov byte [cs:st_mask_text], 0
        popad
        ret

%ifdef RDCU_TEST_RSTNH
; Never defined by scripts\build.ps1: a reading's own build (design record 0019,
; question 544). Once in the run, in the middle of a resume event's stop
; (apm_stoparg RDCU_TA_STOPNH), the stop of rdcu_restart_watch made as for a
; Ctrl+Alt+Del in the keyboard intercept that no restart follows (the RTC's part
; left out): with 1, after the stop's first call, not answered stopped (the stop
; asked, not yet made); with 2, after the call that answers it stopped (the stop
; made with no hand-back, its start not yet asked). With 3 (question 592), the
; same call marks the run, and apm_start_body then takes each of the resume
; event's start calls as refused, so that the start is owed (ho_owed), and makes
; the restart's stop after its line: a restart while a start is owed, the
; controllers stopped with no hand-back. EAX the call's answer; every register
; and the flags kept.
rst_tdone       db 0                    ; 1 made (with 3: marked); 2 with 3: made in the start
rst_test:
        pushf
        cmp byte [cs:apm_stoparg], RDCU_TA_STOPNH
        jne .x
        cmp byte [cs:rst_tdone], 0
        jne .x
        cmp eax, -1
        je .x
        test eax, RDCU_TR_STOPPED
%if RDCU_TEST_RSTNH = 1
        jnz .x
        cmp dword [cs:apm_calls], 1
        jne .x
%else
        jz .x
%endif
        mov byte [cs:rst_tdone], 1
%if RDCU_TEST_RSTNH = 3
        jmp .x                          ; made after the start's refused calls (apm_start_body)
%endif
        pushad
        mov si, e9_rst
        call e9_str
        mov si, e9_rs1
        mov byte [cs:rst_how], 1
        call rdcu_rst_stop
        popad
.x:     popf
        ret
; DRAFT wording for the maintainers.
%if RDCU_TEST_RSTNH = 3
e9_rst          db 'shell: test: stopping for a restart after the resume event', 27h, 's start was refused, case 3', 13, 10, 0
%else
e9_rst          db 'shell: test: stopping for a restart in the resume event', 27h, 's stop, case ', '0' + RDCU_TEST_RSTNH, 13, 10, 0
%endif
%endif

; the start: asked by one call, a few times where callcore refuses
apm_start_body:
        mov cx, 8
.l:     mov eax, RDCU_E_TIMER
        mov ebx, RDCU_TA_START
%ifdef RDCU_TEST_RSTNH
%if RDCU_TEST_RSTNH = 3
        ; the reading's build (rst_test): the resume event's start calls taken as refused
        cmp byte [cs:rst_tdone], 1
        jne .call
        mov eax, -1
        jmp .ans
.call:
%endif
%endif
        call rdcu_timed
.ans:   cmp eax, -1
        jne .x
        loop .l
        mov byte [cs:ho_owed], 1        ; made before the next call admitted (rdcu_timed; record 0002, section 4.16)
        mov si, e9_apm11
        call e9_str
%ifdef RDCU_TEST_RSTNH
%if RDCU_TEST_RSTNH = 3
        cmp byte [cs:rst_tdone], 1
        jne .x
        mov byte [cs:rst_tdone], 2
        pushad                          ; the restart's stop, the start owed
        mov si, e9_rst
        call e9_str
        mov si, e9_rs1
        mov byte [cs:rst_how], 1
        call rdcu_rst_stop
        popad
%endif
%endif
.x:     ret

stop_run        db 0
stop_gen        dw 0
%if RDCU_API_V09
s14_stops       dw 0
%endif
apm_newstop     db 0                    ; no accepted call of this stop yet
apm_late        db 0                    ; the last stop not answered within APM_TICKS
e9_apm12        db 'shell: APM: the stop not proven: the suspend refused, AH=60h', 13, 10, 0
e9_apm1         db 'shell: APM: 5307h, state ', 0
e9_apm2         db 'shell: APM: back from the BIOS, CF=', 0
e9_apm3         db ' AH=', 0
e9_apm4         db 'shell: APM: resume event ', 0
e9_apm5         db ', after this driver', 27h, 's stop: nothing more', 13, 10, 0
e9_apm6         db ', no stop of this driver before it: the controllers stopped and started afresh', 13, 10, 0
e9_apm7         db 'shell: APM: the stop not answered within 91 ticks; calls ', 0
e9_apm8         db 'shell: APM: the controllers stopped; calls ', 0
e9_apm9         db ', ticks ', 0
e9_apm10        db 13, 10, 0
e9_apm11        db 'shell: APM: the start not asked: the image refused 8 calls', 13, 10, 0
